"""Read-only saved-map index, shared across maps by source fingerprint."""
from __future__ import annotations

import hashlib
from contextlib import ExitStack
import threading
import io
import json
import os
from project_paths import ROOT, dependency_path
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zlib
from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
from pathlib import Path

KIT = dependency_path("SC2_TOOLKIT", ROOT / ".work/SC2EditorMCP")
GAME = Path(os.getenv("SC2_INSTALL", r"C:\Program Files (x86)\StarCraft II"))
CACHE = Path(os.getenv("SC2_ACCEL_CACHE", str(Path(__file__).resolve().parent / ".work/cache")))
ARCHIVE = KIT / "native/bin/windows-x64/sc2-mcp-archive.exe"
IMAGE = (".dds", ".png", ".jpg", ".jpeg", ".tga", ".bmp")
MEDIA = (*IMAGE, ".m3")
HERE = Path(__file__).resolve().parent


def run(args, data=None, timeout=90):
    result = subprocess.run(args, input=data, capture_output=True, timeout=timeout,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    if result.returncode:
        raise ValueError(result.stderr.decode("utf8", "replace")[-1200:] or "Ошибка внешнего инструмента")
    return result.stdout


def atomic(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as out:
        tmp = Path(out.name)
        try:
            out.write(data)
        finally:
            out.close()
    try:
        os.replace(tmp, path)
    finally:
        tmp.unlink(missing_ok=True)


def norm(value):
    return value.replace("\\", "/").lower()


@lru_cache(maxsize=32)
def localized_tables(locale):
    return frozenset(f"{lang}.sc2data/localizeddata/{table}.txt"
                     for lang in (locale.lower(), "enus")
                     for table in ("gamestrings", "triggerstrings"))


def kind(name, locale):
    n = norm(name)
    if n.startswith("base.sc2data/gamedata/") and n.endswith(".xml"):
        return "catalog"
    if n in localized_tables(locale):
        return "text"
    if n == "triggers" or n.endswith(".sc2lib"):
        return "trigger"
    if n == "documentinfo":
        return "doc"
    if n.endswith(MEDIA):
        return "asset"
    return ""


def fingerprint(source, locale):
    digest = hashlib.sha256(f"v9|{source}|{locale}".encode())
    if source.is_file():
        with source.open("rb") as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(chunk)
    else:
        for path in sorted(source.rglob("*")):
            if path.is_file() and (kind(path.relative_to(source).as_posix(), locale) or path.name.lower() == "t3heightmap"):
                st = path.stat()
                digest.update(repr((str(path), st.st_size, st.st_mtime_ns)).encode())
                # Directory contents may be replaced with timestamps preserved.
                if kind(path.relative_to(source).as_posix(), locale) in ("text","catalog","trigger","doc"):
                    digest.update(hashlib.sha256(path.read_bytes()).digest())
    return digest.hexdigest()


def read(source, entry):
    if source.is_dir():
        return (source / entry).read_bytes()
    from archive import read_entry
    return read_entry(source, entry)


def field_values(element):
    return sorted({value for child in element.iter() for key, value in child.attrib.items()
                   if key not in ("id", "Id") and value})


def build(source, locale, cache, *, key=None, models_only=False, cancelled=None):
    if key is None:
        key = fingerprint(source, locale)
    dest = cache / "index" / (key + ".z")
    if not models_only and dest.exists():
        try:
            return json.loads(zlib.decompress(dest.read_bytes())), key
        except (ValueError, zlib.error):
            pass
    if source.is_dir():
        names = [p.relative_to(source).as_posix() for p in source.rglob("*") if p.is_file()]
    else:
        names = [e["localPath"] for e in json.loads(run([ARCHIVE, "inspect", source]))["entries"]
                 if not e["internal"] and e["locale"] == 0]
    rows, labels, deps, warnings = [], {}, [], []
    assets, components = {}, []
    for name in names:
        category = kind(name, locale)
        if category == "asset":
            if not models_only or name.lower().endswith(".m3"):
                assets[norm(name)] = name
        elif category and (not models_only or category in ("doc", "text")
                           or category == "catalog" and Path(name).stem.casefold() in ("model", "modeldata")):
            components.append(name)
    components.sort(key=lambda name: (not norm(name).startswith("enus."), name))
    def parse_blob(name, blob):
        rows, labels, deps, warnings = [], {}, [], []
        k = kind(name, locale)
        if k == "text":
            for line in blob.decode("utf-8-sig", "replace").splitlines():
                key_name, sep, value = line.partition("=")
                if sep:
                    labels[key_name] = value
            return rows, labels, deps, warnings
        try:
            root = ET.fromstring(blob)
        except ET.ParseError as exc:
            warnings.append(f"{name}: {exc}")
            return rows, labels, deps, warnings
        if k == "doc":
            deps = [v.text for v in root.findall("./Dependencies/Value") if v.text]
        elif k == "trigger":
            libraries = [("",root)] + [(item.get("Id",""), item) for item in root.iter("Library")]
            for library_id, parent in libraries:
                for el in parent.findall("Element"):
                    if el.get("Type") != "Trigger" or not el.get("Id"):
                        continue
                    ident = el.get("Id")
                    if library_id:
                        ident = f"lib_{library_id}_{ident}"
                    rows.append(["Trigger", ident, "Trigger", name, f"Trigger/Name/{ident}", "",
                                 ET.tostring(el, encoding="unicode"), field_values(el)])
        else:
            domain = re.sub(r"Data$", "", Path(name).stem, flags=re.I)
            if domain.islower():
                domains = ("Unit Effect Abil Actor Model Behavior Button Sound Validator Upgrade Weapon "
                           "Requirement RequirementNode Accumulator Footprint Item Loot Mover Turret Terrain "
                           "DataCollection DataCollectionPattern PlayerResponse").split()
                domain = next((d for d in domains if d.lower() == domain),domain.capitalize())
            for el in root:
                ident = el.get("id")
                if not ident:
                    continue
                label = el.find("Name")
                asset = next((v.get("value") for v in el if v.get("value", "").lower().endswith(MEDIA)), "")
                rows.append([domain, ident, el.tag, name, label.get("value", "") if label is not None else "",
                             asset, ET.tostring(el, encoding="unicode"), field_values(el)])
        return rows, labels, deps, warnings

    from native import WORKERS
    from archive import opened, read_open
    directory = source.is_dir()
    mode = os.getenv("SC2_ACCEL_MPQ", "original") if not directory else "original"
    reuse = mode in ("serial","thread")
    workers = 1 if mode == "serial" else WORKERS
    local = threading.local()
    lock = threading.Lock()

    def parse(name):
        if cancelled and cancelled():
            raise InterruptedError("Index generation changed")
        if reuse:
            if not hasattr(local, "archive"):
                with lock:
                    local.archive = handles.enter_context(opened(source))
            blob = read_open(local.archive, name)
        else:
            blob = read(source, name)
        if not directory or os.getenv("SC2_ACCEL_COMPONENTS") != "1":
            return parse_blob(name, blob)
        # Cache only decoding. Object overrides, localization and links are
        # resolved in deterministic component order on every reconstruction.
        identity = json.dumps(["parts-v1",locale,name],ensure_ascii=False).encode()
        part = cache / "parts" / (hashlib.sha256(identity + blob).hexdigest()+".z")
        try:
            return json.loads(zlib.decompress(part.read_bytes()))
        except (OSError,ValueError,zlib.error):
            parsed = parse_blob(name,blob)
            atomic(part,zlib.compress(json.dumps(parsed,ensure_ascii=False).encode(),1))
            return parsed

    # Handles never outlive a build and close after every reader has joined.
    with ExitStack() as handles, ThreadPoolExecutor(max_workers=workers) as pool:
        for new_rows, new_labels, new_deps, new_warnings in pool.map(parse, components):
            rows.extend(new_rows)
            labels.update(new_labels)
            deps.extend(new_deps)
            warnings.extend(new_warnings)
    if cancelled and cancelled():
        raise InterruptedError("Index generation changed")
    result = dict(rows=rows, labels=labels, deps=deps, assets=assets, warnings=warnings)
    if fingerprint(source, locale) != key:
        raise ValueError(f"Источник изменился во время чтения: {source}")
    if not models_only:
        atomic(dest, zlib.compress(json.dumps(result, ensure_ascii=False).encode(), 1))
    return result, key


class Library:
    def __init__(self, path, locale="ruRU", cache=CACHE, roots=(), game_cache=CACHE):
        self.path = Path(path).resolve(strict=True)
        self.cache = Path(cache)
        self.locale = locale
        self.keys = {}
        self.assets, self.warnings, self.layers = {}, [], []
        labels, objects, visited, active = {}, {}, set(), set()

        def visit(source):
            if source in visited:
                return
            if source in active:
                self.warnings.append(f"Циклическая зависимость: {source}")
                return
            active.add(source)
            data, key = build(source, locale, self.cache)
            self.keys[source] = key
            for spec in data["deps"]:
                file = re.search(r"(?:^|,)file:([^,]+)", spec, re.I)
                directories = [source.parent, *map(Path, roots), GAME]
                found = None
                if file:
                    relative = Path(file[1].replace("\\", "/"))
                    if not relative.is_absolute() and ".." not in relative.parts:
                        found = next((p.resolve() for d in directories for p in [d/relative, d/relative.name]
                                      if p.exists()), None)
                mod = relative_mod(spec)
                if not found and casc_root and mod and (casc_root/mod/".ready").is_file():
                    found = casc_root/mod
                if found:
                    visit(found)
                else:
                    self.warnings.append(f"Зависимость вне локального индекса: {spec}")
            labels.update(data["labels"])
            self.assets.update({n: (source, entry, key) for n, entry in data["assets"].items()})
            for row in data["rows"]:
                objects[row[0], row[1]] = (*row, source)
            self.warnings.extend(data["warnings"])
            self.layers.append(source)
            active.remove(source)
            visited.add(source)

        from casc import catalog_root, relative_mod
        casc_root = catalog_root(game_cache,locale)
        visit(self.path)
        self.rows = []
        self.references = {}
        identifiers = {ident for domain, ident in objects if domain != "Trigger"}
        for domain, ident, klass, component, name, asset, xml, values, source in objects.values():
            for target in identifiers.intersection(values):
                self.references.setdefault(target, []).append(len(self.rows))
            default = f"{domain}/Name/{ident}"
            title = labels.get(name or default, name or "")
            self.rows.append((domain, ident, title, klass, source.name, asset, xml, component))
        for _, (source, entry, _) in self.assets.items():
            self.rows.append(("Asset", entry, Path(entry).name, Path(entry).suffix, source.name, entry, "", entry))
        self.terms = [(" ".join(row[:6]) + (" " + row[6] if row[0] == "Trigger" else "")).casefold().replace("\\", "/")
                      for row in self.rows]
        from native import SearchIndex
        self.native_index = SearchIndex(self.terms)
        self.groups = {"Все": (range(len(self.rows)), self.native_index)}
        for name, domains in (("Триггеры", {"Trigger"}), ("Модели и иконки", {"Asset","Model","Button"}),
                              ("Data", None)):
            indices = [i for i,row in enumerate(self.rows)
                       if (row[0] in domains if domains else row[0] not in ("Trigger","Asset"))]
            self.groups[name] = (indices, SearchIndex([self.terms[i] for i in indices]))
        models = [i for i,row in enumerate(self.rows)
                  if row[0] == "Model" or (row[0] == "Asset" and row[1].lower().endswith(".m3"))]
        self.groups["Модели"] = (models, SearchIndex([self.terms[i] for i in models]))
        self.search = lru_cache(maxsize=128)(self._search)

    def _search(self, query, group="Все", limit=400):
        terms = query.casefold().replace("\\","/").split()
        indices, index = self.groups[group]
        if not terms:
            return list(indices[:limit])
        result = []
        hits = index.find(terms)
        i = hits.find(1)
        while i >= 0 and len(result) < limit:
            result.append(indices[i])
            i = hits.find(1, i + 1)
        return result

    def _snapshot_bytes(self, source, entry):
        before = source.stat()
        if fingerprint(source,self.locale) != self.keys[source]:
            raise ValueError("Карта или зависимость изменилась. Обновите индекс.")
        data = read(source,entry)
        after = source.stat()
        if (before.st_mtime_ns,before.st_size) != (after.st_mtime_ns,after.st_size):
            raise ValueError("Источник изменился при чтении. Обновите индекс.")
        return data

    def relief(self):
        from native import terrain_image
        dest = self.cache / "preview" / ("hmap-v1-" + self.keys[self.path] + ".png")
        if not dest.exists():
            result = terrain_image(self._snapshot_bytes(self.path,"t3HeightMap"))
            out = io.BytesIO()
            result.save(out,"PNG")
            atomic(dest,out.getvalue())
        return dest

    def preview(self, asset):
        info = self.assets.get(norm(asset))
        if not info:
            raise ValueError("Ресурс отсутствует в подключённых локальных источниках.")
        source, entry, key = info
        digest = hashlib.sha256((key + "|" + entry).encode()).hexdigest()
        dest = self.cache / "preview" / (digest + ".png")
        if not dest.exists():
            blob = self._snapshot_bytes(source, entry)
            if entry.lower().endswith(".m3"):
                png = run(["node", HERE / "model.mjs", KIT], blob)
            else:
                from PIL import Image
                with Image.open(io.BytesIO(blob)) as img:
                    img.thumbnail((360, 330))
                    out = io.BytesIO()
                    img.convert("RGBA").save(out, "PNG")
                    png = out.getvalue()
            atomic(dest, png)
        return dest
