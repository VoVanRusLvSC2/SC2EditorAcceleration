"""Progressive model index for a document and its installed dependencies."""

import base64
import ctypes as c
from ctypes import wintypes as w
import json
import re
import stat
import subprocess
import xml.etree.ElementTree as ET
import zlib
from collections import OrderedDict, deque
from threading import Lock
from archive_identity import coarse_clock
from contextlib import ExitStack, contextmanager
from pathlib import Path

from casc import catalog_root, relative_mod
from core import CACHE, GAME, KIT, atomic, build, fingerprint
from workload import budget


def model_row(row, labels, source):
    domain, ident, _, _, label, _, xml, _ = row[:8]
    if domain.casefold() != "model":
        return None
    if xml is None:
        return model_values(ident,row[5],source,labels.get(label or "Model/Name/"+ident,""))
    return catalog_model(
        ET.fromstring(xml), source, labels.get(label or "Model/Name/" + ident, "")
    )


def catalog_model(el, source, title=""):
    ident = el.get("id")
    if not ident or not el.tag.startswith("CModel"):
        return None
    field = el.find("Model")
    path = field.get("value", "") if field is not None else el.get("Model", "")
    return model_values(ident,path,source,title)


def model_values(ident,path,source,title=""):
    if not path.lower().endswith(".m3") or "#" in path:
        path = ""
    return ("Model", ident, path.replace("/", "\\"), source, title)


def asset_path(name):
    value = name.replace("\\", "/").strip("/")
    first, _, tail = value.partition("/")
    if first.casefold().endswith((".sc2assets", ".sc2data")):
        value = tail
    return value.replace("/", "\\") if value.lower().endswith(".m3") else ""


@contextmanager
def casc_reader():
    proc = subprocess.Popen(
        [KIT / "native/bin/windows-x64/sc2-mcp-casc.exe", GAME],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        text=True,
        encoding="utf8",
        creationflags=subprocess.CREATE_NO_WINDOW
        | subprocess.BELOW_NORMAL_PRIORITY_CLASS,
    )

    def request(command, *args):
        proc.stdin.write("\t".join(["1", command, *map(str, args)]) + "\n")
        proc.stdin.flush()
        reply = json.loads(proc.stdout.readline())
        if "error" in reply:
            raise OSError(str(reply["error"]))
        return reply["result"]

    try:
        yield request
    finally:
        proc.stdin.close()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.terminate()
            proc.wait()
        proc.stdout.close()


def pages(request, prefix, query):
    offset = 0
    while offset is not None:
        page = request("list", prefix, query, offset, 100)
        yield page["items"]
        following = page.get("nextOffset")
        if following is not None and following <= offset:
            raise ValueError("CASC returned a repeated page")
        offset = following


def file_xml(request, item, *, project=False):
    if not item["local"] or item["size"] > 32 * 1024 * 1024:
        return None
    blob = request("read", item["path"], 0, item["size"])
    if blob["contentKey"] != item["contentKey"]:
        raise ValueError("CASC changed during indexing")
    raw=base64.b64decode(blob["base64"],validate=True)
    if project:
        from native import model_fields, WORKERS
        with budget.slots(WORKERS):
            rows=model_fields(raw)
        if rows is not None:
            return rows
    return ET.fromstring(raw)


def find_asset_files(request, prefix, query):
    """Use the open CASC name index to resolve a model before scanning catalogs."""
    if not re.fullmatch(r"[a-z0-9_ /.-]{3,240}", query) or ".." in query:
        return []
    needle = query if query.startswith("assets/") else "/" + query.strip("/")
    page = request("list", prefix, needle, 0, 100)
    rows = []
    for item in page["items"]:
        match = re.fullmatch(r"((?:mods|campaigns)/[^/]+[.]sc2(?:mod|campaign))/base[.]sc2assets/(.+[.]m3)", item["path"], re.I)
        if item["local"] and match:
            source, name = match.groups()
            path = asset_path(name)
            rows.append(("Файл", "", path, source, Path(path).stem))
    return rows


def change_time(path):
    # FileBasicInfo.ChangeTime detects same-size writes followed by restoring
    # LastWriteTime on NTFS. Open for attributes only and permit save/rename.
    import win32file
    import pywintypes
    basic = (c.c_longlong * 5)()
    try:
        handle = win32file.CreateFile(str(path), 0x80, 7, None, 3, 0, None)
    except pywintypes.error as exc:
        raise OSError("Could not verify local dependency") from exc
    try:
        if c.windll.kernel32.GetFileInformationByHandleEx(w.HANDLE(int(handle)),0,
                                                          c.byref(basic),c.sizeof(basic)):
            return basic[3]
        return fingerprint(path,"ruRU")
    finally:
        handle.Close()


def _watch_fields(record):
    # CPython 3.11 exposes the low 32 bits of the volume ID and nanoseconds
    # since the Unix epoch. The native key keeps the full 128-bit file ID.
    serial,number,size,written,created,changed=record
    return (serial&0xffffffff,int.from_bytes(number,"little"),size,
            (written-116444736000000000)*100,(created-116444736000000000)*100,changed)

# Multiple equal-size writes can share the same NTFS ChangeTime. Capture the
# system tick before querying the file. Only stamps first seen in that tick
# need a content check. Once it ends, seal the digest with one last read.
_guarded=OrderedDict()
_guard_lock=Lock()

def _guard_stamp(path,fields,observed):
    changed=fields[-1]
    if not isinstance(changed,int):
        return fields  # change_time already returned a fingerprint
    settled=changed<observed
    if settled and not _guarded:
        return fields
    key=(str(path),fields)
    with _guard_lock:
        if settled:
            if key not in _guarded:
                return fields
            digest=_guarded[key]
            if digest is not None:
                return (*fields,digest)
        else:
            _guarded[key]=None
            _guarded.move_to_end(key)
            if len(_guarded)>64:
                _guarded.popitem(last=False)
    # No lock held across I/O. Eviction can trigger a conservative refresh
    # (different tuple lengths), never an unchecked seven-field match.
    digest=fingerprint(path,"ruRU")
    if settled:
        with _guard_lock:
            if key in _guarded:
                _guarded[key]=digest
    return (*fields,digest)

def source_stamp(path):
    """Cheap revalidation hint. Persistent cache hits still use a content hash."""
    from launch_cache import native_stamp
    observed=coarse_clock()
    data=native_stamp(path)
    if data is not False:
        return _guard_stamp(path,_watch_fields(data),observed) if data is not None else None
    try:
        info = path.stat()
        if stat.S_ISDIR(info.st_mode):
            return fingerprint(path, "ruRU")
        fields=(info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns, change_time(path))
        return _guard_stamp(path,fields,observed)
    except FileNotFoundError:
        return None


def current_sources(watched):
    return all(source_stamp(path) == old for path,old in watched.items())


def batches(document, installed=False, *, priority=None, cancelled=lambda:False,
            watched=None, before_dependencies=None):
    def check():
        budget.checkpoint(cancelled)
        if cancelled():
            raise InterruptedError("Superseded model index")

    def watch(path):
        if watched is not None and path not in watched:
            watched[path] = source_stamp(path)

    check()
    watch(GAME/".build.info")
    document = Path(document).resolve(strict=True)
    mods = deque()
    local = deque([document])
    seen = set()
    while local:
        check()
        source = local.popleft()
        if source in seen:
            continue
        seen.add(source)
        from launch_cache import index_key,native_stamp
        initial=None
        if watched is not None and source not in watched:
            observed=coarse_clock()
            record=native_stamp(source)
            if record:
                watched[source]=_guard_stamp(source,_watch_fields(record),observed)
                if record[-1]<observed:
                    initial=record
            else:
                watch(source)
        key=index_key(source,"ruRU",cancelled=cancelled,initial=initial)
        dest = CACHE / "model-rows-v1" / (key + ".z")
        try:
            rows, deps = json.loads(zlib.decompress(dest.read_bytes()))
        except (FileNotFoundError, ValueError, zlib.error):
            data, _ = build(source, "ruRU", CACHE, key=key, models_only=True, cancelled=cancelled, project_models=True)
            rows = [
                r
                for row in data["rows"]
                if (r := model_row(row, data["labels"], str(source)))
            ]
            for entry in data["assets"].values():
                path = asset_path(entry)
                if path:
                    rows.append(("Файл", "", path, str(source), Path(path).stem))
            deps = data["deps"]
            packed=zlib.compress(json.dumps([rows,deps],ensure_ascii=False).encode(),1)
            check()
            from launch_cache import verify_saved
            verify_saved(source,"ruRU",key)
            atomic(dest,packed)
        else:
            from launch_cache import verify_saved
            verify_saved(source,"ruRU",key)
        check()
        yield rows
        if source == document and before_dependencies:
            before_dependencies()
        check()
        for spec in deps:
            mod = relative_mod(spec)
            if mod:
                found = None
                for candidate in (source.parent/mod, source.parent/Path(mod).name, GAME/mod):
                    watch(candidate)
                    if candidate.exists():
                        found = candidate
                        break
                if found:
                    local.append(found.resolve())
                if not found or found.resolve().is_relative_to(GAME.resolve()):
                    mods.append(mod)
    mods.append("mods/core.sc2mod")
    base = catalog_root(CACHE, "ruRU")
    if base is None:
        return
    all_installed = installed
    seen_mods = set()
    request = None
    with ExitStack() as cleanup:
        last_query = None
        checked = set()

        def prioritized(command, *args):
            nonlocal last_query
            check()
            if priority is not None:
                query, publish = priority()
                if query != last_query:
                    checked.clear()
                    last_query = query
                prefixes = ("mods/", "campaigns/") if all_installed else (mod + "/",)
                for prefix in prefixes:
                    if query and prefix not in checked:
                        checked.add(prefix)
                        found = find_asset_files(reader, prefix, query)
                        if found:
                            check()
                            publish(found)
            return reader(command, *args)
        while mods or installed:
            check()
            if not mods:
                installed = False
                if request is None:
                    reader = cleanup.enter_context(casc_reader())
                    request = prioritized
                suffix = "/base.sc2data/gamedata/modeldata.xml"
                for domain in ("mods/", "campaigns/"):
                    for items in pages(request, domain, suffix):
                        mods.extend(
                            item["path"][: -len(suffix)]
                            for item in items
                            if item["local"]
                            and re.fullmatch(
                                r"(?:mods|campaigns)/[^/]+[.]sc2(?:mod|campaign)"
                                + re.escape(suffix),
                                item["path"],
                            )
                        )
                continue
            mod = mods.popleft()
            if mod in seen_mods:
                continue
            seen_mods.add(mod)
            dest = base / "model-index-v2" / (mod + ".z")
            if dest.is_file():
                try:
                    saved = json.loads(zlib.decompress(dest.read_bytes()))
                    mods.extend(saved["deps"])
                    yield saved["rows"]
                    continue
                except (KeyError, ValueError, zlib.error):
                    pass
            if request is None:
                reader = cleanup.enter_context(casc_reader())
                request = prioritized
            rows = []
            deps = []
            resolved = False
            for items in pages(request, mod + "/", "documentinfo"):
                for item in items:
                    if item["path"] == mod + "/documentinfo":
                        root = file_xml(request, item)
                        if root is not None:
                            deps = [
                                v
                                for e in root.findall("./Dependencies/Value")
                                if (v := relative_mod(e.text or ""))
                            ]
            mods.extend(deps)
            for items in pages(request, mod + "/", "modeldata.xml"):
                batch = []
                for item in items:
                    if item["path"] != mod + "/base.sc2data/gamedata/modeldata.xml":
                        continue
                    root = file_xml(request, item, project=True)
                    if root is not None:
                        resolved=True
                        if isinstance(root,list):
                            batch.extend(model_values(ident,path,mod) for ident,_,path in root)
                        else:
                            batch.extend(r for el in root if (r := catalog_model(el, mod)))
                rows.extend(batch)
                if batch:
                    yield batch
            for items in pages(request, mod + "/", ".m3"):
                batch = []
                for item in items:
                    relative = item["path"][len(mod) + 1 :]
                    if not relative.startswith("base.sc2assets/"):
                        continue
                    path = asset_path(relative)
                    if path and item["local"]:
                        batch.append(
                            ("Файл", "", path, mod, path.rsplit("\\", 1)[-1][:-3])
                        )
                rows.extend(batch)
                if batch:
                    yield batch
            if rows or resolved:
                atomic(
                    dest,
                    zlib.compress(
                        json.dumps(
                            {"deps": deps, "rows": rows}, ensure_ascii=False
                        ).encode(),
                        1,
                    ),
                )
