"""Read-only saved-map index, shared across maps by source fingerprint."""
from __future__ import annotations

import hashlib
from contextlib import ExitStack
from collections import OrderedDict
import threading
import io
import json
import os
from project_paths import ROOT, GAME, dependency_path
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zlib
from concurrent.futures import ThreadPoolExecutor, ProcessPoolExecutor
from concurrent.futures.process import BrokenProcessPool
from functools import lru_cache
from pathlib import Path
from workload import budget
from document_index import NON_DATA, TRIGGER_GROUP, layout_rows, trigger_rows, property_names

KIT = dependency_path("SC2_TOOLKIT", ROOT / ".work/SC2EditorMCP")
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
    if n.endswith(".sc2layout"):
        return "layout"
    if n == "triggers" or n.endswith(".sc2lib"):
        return "trigger"
    if n == "documentinfo":
        return "doc"
    if n.endswith(MEDIA):
        return "asset"
    return ""


def fingerprint(source, locale):
    digest = hashlib.sha256(f"v5-index-3|{source}|{locale}".encode())
    if source.is_file():
        with source.open("rb") as stream:
            hashlib.file_digest(stream,lambda:digest)
    else:
        for path in sorted(source.rglob("*")):
            if path.is_file() and (kind(path.relative_to(source).as_posix(), locale) or path.name.lower() == "t3heightmap"):
                st = path.stat()
                digest.update(repr((str(path), st.st_size, st.st_mtime_ns)).encode())
                # Directory contents may be replaced with timestamps preserved.
                if kind(path.relative_to(source).as_posix(), locale) in ("text","catalog","trigger","doc","layout"):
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


def data_domain(name):
    domain = re.sub(r"Data$", "", Path(name).stem, flags=re.I)
    if domain.islower():
        domains = ("Unit Effect Abil Actor Model Behavior Button Sound Validator Upgrade Weapon "
                   "Requirement RequirementNode Accumulator Footprint Item Loot Mover Turret Terrain "
                   "DataCollection DataCollectionPattern PlayerResponse").split()
        domain = next((d for d in domains if d.lower() == domain),domain.capitalize())
    return domain

def _project_saved(name,blob,k):
    if k not in ("catalog","trigger","layout") or os.getenv("SC2_ACCEL_SAVED_XML","all") not in ("all",k):
        return None
    try:
        from native import saved_records
    except (ImportError,OSError):
        return None
    rows=saved_records(blob,name,k,data_domain(name) if k=="catalog" else "")
    if rows is not None:
        return rows,{},[],[]
    return None

def parse_component(name, blob, locale, attempt_native=True):
    rows, labels, deps, warnings = [], {}, [], []
    k = kind(name, locale)
    if k == "text":
        for line in blob.decode("utf-8-sig", "replace").splitlines():
            key_name, sep, value = line.partition("=")
            if sep:
                labels[key_name] = value
        return rows, labels, deps, warnings
    if attempt_native:
        projected=_project_saved(name,blob,k)
        if projected is not None:
            return projected
    try:
        root = ET.fromstring(blob)
    except ET.ParseError as exc:
        warnings.append(f"{name}: {exc}")
        return rows, labels, deps, warnings
    if k == "doc":
        deps = [v.text for v in root.findall("./Dependencies/Value") if v.text]
    elif k == "trigger":
        rows.extend(trigger_rows(root,name))
    elif k == "layout":
        rows.extend(layout_rows(root,name))
    else:
        domain = data_domain(name)
        for el in root:
            ident = el.get("id")
            if not ident:
                continue
            label = el.find("Name")
            asset = next((v.get("value") for v in el if v.get("value", "").lower().endswith(MEDIA)), "")
            rows.append([domain, ident, el.tag, name, label.get("value", "") if label is not None else "",
                         asset, ET.tostring(el, encoding="unicode"), field_values(el),property_names(el)])
    return rows, labels, deps, warnings


class ComponentCache:
    """Bound serialized rows by bytes and entries. Callers never share mutable records."""
    def __init__(self, limit=32*1024*1024, count=512):
        self.items=OrderedDict()
        self.lock=threading.Lock()
        self.size=0
        self.limit=limit
        self.count=count

    def get(self,key):
        with self.lock:
            data=self.items.get(key)
            if data is not None:
                self.items.move_to_end(key)
        return json.loads(data) if data is not None else None

    def put(self,key,data):
        if len(data)>self.limit:
            return
        with self.lock:
            self.size-=len(self.items.pop(key,b""))
            self.items[key]=data
            self.size+=len(data)
            while self.size>self.limit or len(self.items)>self.count:
                self.size-=len(self.items.popitem(last=False)[1])


components_cache=ComponentCache()

@lru_cache(maxsize=1)
def snapshots():
    from frozen_components import FrozenComponents
    return FrozenComponents(limit=96*1024*1024)

@lru_cache(maxsize=1)
def _library_components():
    from frozen_components import LibraryComponents
    return LibraryComponents()

@lru_cache(maxsize=1)
def _last_document():
    return LastDocument()

def serialize_index(data):
    compact=os.getenv("SC2_ACCEL_COMPACT_JSON")=="1"
    return json.dumps(data,ensure_ascii=False,separators=(",",":") if compact else None).encode()



def archive_names(source):
    mode=os.getenv("SC2_ACCEL_MANIFEST","native")
    if mode in ("native","python"):
        try:
            from archive_manifest import names
            from native import lib
            fn=lib.EnumerateMapNames if mode=="native" else None
            return names(source,fn)
        except (AttributeError,ImportError,OSError,ValueError):
            # Preserve the toolkit inspector and its diagnostics for unsupported
            # DLLs, incomplete enumeration, malformed paths or unknown formats.
            pass
    return [e["localPath"] for e in json.loads(run([ARCHIVE,"inspect",source]))["entries"]
            if not e["internal"] and e["locale"]==0]


def build(source, locale, cache, *, key=None, models_only=False, cancelled=None, project_models=False, _readonly=False, _demand=None, _large=None):
    names = None
    prepared = {}
    if key is None and source.is_dir() and not models_only:
        allowance = min(64,int(os.getenv("SC2_ACCEL_DIR_CACHE_MIB","8")))
        if allowance>0:
            from source_manifest import scan
            key, names, prepared = scan(source,locale,kind,allowance*1024*1024,cancelled)
            if _large and sum(map(len,prepared.values()))>=1024*1024:
                _large()
    if key is None:
        from launch_cache import index_key
        key = index_key(source,locale,cancelled=cancelled)
    dest = cache / "index" / (key + ".z")
    retain=(_readonly and not models_only and os.getenv("SC2_ACCEL_RETAIN_INDEX","1")=="1")
    if not models_only:
        if retain:
            existing=_last_document().get(dest)
            if existing is not None:
                from launch_cache import verify_saved
                verify_saved(source,locale,key)
                return existing,key
        try:
            unpacked=zlib.decompress(dest.read_bytes())
            existing=json.loads(unpacked)
            length=len(unpacked)
            del unpacked
        except (FileNotFoundError,ValueError,zlib.error):
            pass
        else:
            from launch_cache import verify_saved
            verify_saved(source,locale,key)
            if retain:
                _last_document().put(dest,existing,length)
            return existing,key
    if names is None:
        if source.is_dir():
            names = [p.relative_to(source).as_posix() for p in source.rglob("*") if p.is_file()]
        else:
            names = archive_names(source)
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
    from native import WORKERS
    from archive import opened, read_open
    directory = source.is_dir()
    mode = os.getenv("SC2_ACCEL_MPQ", "thread") if not directory else "original"
    reuse = mode in ("serial","thread")
    workers = 1 if mode == "serial" else min(WORKERS,max(1,len(components)))
    if _demand is not None and _demand() and directory and not models_only:
        # Keep independent components from queueing behind one another for
        # Python row materialization while the caller is still typing.
        try:
            requested=int(os.getenv("SC2_ACCEL_OPEN_WORKERS","4"))
        except ValueError:
            requested=4
        workers=min(workers,max(1,requested))
    # Windows spawn is expensive. Only start worker processes on large,
    # uncached components. Never transfer StormLib handles to child processes.
    process_limit = min(workers,4)
    threshold = int(os.getenv("SC2_ACCEL_XML_KIB","1024")) * 1024
    processes = None
    adaptive_threshold = int(os.getenv("SC2_ACCEL_BATCH_KIB","0")) * 1024
    batch_minimum = max(1,int(os.getenv("SC2_ACCEL_BATCH_MIN","2")))
    misses = 0
    snapshot_mode=os.getenv("SC2_ACCEL_FREEZE","private")
    frozen=snapshots() if snapshot_mode in ("ro","copy") else None
    private=_library_components() if _readonly and snapshot_mode=="private" else None
    json_mode=os.getenv("SC2_ACCEL_JSON_PARTS","join")
    slices=None
    if (private is not None and not models_only and json_mode in ("join","stream")
            and os.getenv("SC2_ACCEL_COMPACT_JSON")!="1"):
        from component_json import RowSlices,row_bytes
        slices=RowSlices()
    local_xml=os.getenv("SC2_ACCEL_XML_THREADS","1")=="1"
    def parse_blob(name,blob):
        nonlocal processes, misses
        attempt_native=True
        import __main__
        large = threshold>0 and len(blob)>=threshold
        batch = threshold>0 and adaptive_threshold>0 and len(blob)>=adaptive_threshold
        if ((large or batch) and process_limit>1 and not models_only
                and kind(name,locale) in ("catalog","layout","trigger")
                and Path(getattr(__main__,"__file__","") or "").is_file()):
            # ctypes releases the GIL during projection. Avoid starting Python
            # processes and marshalling whole row sets for supported documents.
            if local_xml:
                projected=_project_saved(name,blob,kind(name,locale))
                if projected is not None:
                    return projected
                attempt_native=False
            # A single edit is faster locally. Switch only after enough
            # independent, uncached XML components have actually arrived.
            if batch:
                with lock:
                    misses += 1
                    parallel = large or misses>=batch_minimum
                if not parallel:
                    return parse_component(name,blob,locale,attempt_native)
            try:
                with lock:
                    if processes is None:
                        processes=handles.enter_context(ProcessPoolExecutor(max_workers=process_limit))
                return processes.submit(parse_component,name,blob,locale,attempt_native).result()
            except (OSError,BrokenProcessPool):
                pass
        return parse_component(name,blob,locale,attempt_native)

    local = threading.local()
    lock = threading.Lock()

    def parse(name):
        with budget.slots(WORKERS,cancelled=cancelled,demand=_demand):
            return read_component(name)

    def read_component(name):
        if cancelled and cancelled():
            raise InterruptedError("Index generation changed")
        if prepared and name in prepared:
            blob = prepared[name]
        elif reuse:
            if not hasattr(local, "archive"):
                with lock:
                    local.archive = handles.enter_context(opened(source))
            blob = read_open(local.archive, name)
        else:
            blob = read(source, name)
        if models_only and project_models and kind(name,locale)=="catalog":
            from native import model_fields
            fields=model_fields(blob)
            if fields is not None:
                return [["Model",ident,"CModel",name,label,path,None,[]] for ident,label,path in fields],{},[],[]
        if (models_only or kind(name,locale) in ("text","doc")
                or os.getenv("SC2_ACCEL_COMPONENTS","1")=="0"):
            return parse_blob(name, blob)
        # Cache only decoding. Object overrides, localization and links are
        # resolved in deterministic component order on every reconstruction.
        identity = json.dumps(["parts-v5.3",locale,name],ensure_ascii=False).encode()
        content = hashlib.sha256(identity)
        content.update(blob)
        part = cache / "parts" / (content.hexdigest()+".z")
        if private is not None:
            snapshot=private.get(part,slices is not None)
            if snapshot is not None:
                return snapshot
        if frozen is not None:
            snapshot=frozen.get(part,_readonly and snapshot_mode=="ro")
            if snapshot is not None:
                return snapshot
        cached=components_cache.get(part)
        if cached is not None:
            return cached
        # A separate file per small XML component costs more than decoding it.
        persist=len(blob)>=512*1024
        if persist:
            try:
                payload=zlib.decompress(part.read_bytes())
                parsed=json.loads(payload)
                if private is not None and private.put(part,parsed,len(payload)):
                    return parsed
                if frozen is None or not frozen.put(part,parsed):
                    components_cache.put(part,payload)
                return parsed
            except (OSError,ValueError,zlib.error):
                pass
        parsed=parse_blob(name,blob)
        saved=frozen is not None and frozen.put(part,parsed)
        if saved and not persist:
            return parsed
        payload=serialize_index(parsed)
        fragment=row_bytes(parsed,payload) if slices is not None else None
        if private is not None:
            saved=private.put(part,parsed,len(payload),fragment)
        if not saved:
            components_cache.put(part,payload)
        if persist:
            atomic(part,zlib.compress(payload,1))
        return (*parsed,fragment) if fragment is not None else parsed

    # Handles never outlive a build and close after every reader has joined.
    window = workers * int(os.getenv("SC2_ACCEL_QUEUE_MULTIPLE","4"))
    with ExitStack() as handles, ThreadPoolExecutor(max_workers=workers) as pool:
        if window>0 and len(components)>window:
            from component_queue import ordered_components
            stream = ordered_components(pool, parse, components, window, cancelled)
        else:
            stream = pool.map(parse, components)
        for record in stream:
            new_rows,new_labels,new_deps,new_warnings=record[:4]
            if slices is not None and len(record)==5:
                slices.add(len(rows),len(new_rows),record[4])
            rows.extend(new_rows)
            labels.update(new_labels)
            deps.extend(new_deps)
            warnings.extend(new_warnings)
    prepared.clear()
    if cancelled and cancelled():
        raise InterruptedError("Index generation changed")
    result = dict(rows=rows, labels=labels, deps=deps, assets=assets, warnings=warnings)
    if slices is not None:
        encoded,length=slices.compress(result,serialize_index,json_mode)
    elif not models_only:
        raw=serialize_index(result)
        length=len(raw)
        encoded=zlib.compress(raw,1)
        del raw
    if cancelled and cancelled():
        raise InterruptedError("Index generation changed")
    if (not directory and os.getenv("SC2_ACCEL_SHARE_VERIFY","1")=="1"
            and os.getenv("SC2_ACCEL_SHARE_ARCHIVES")!="0"):
        from launch_cache import verify_complete
        matches=verify_complete(source,locale,key,cancelled)
    else:
        matches=fingerprint(source,locale)==key
    if not matches:
        raise ValueError(f"Источник изменился во время чтения: {source}")
    if cancelled and cancelled():
        raise InterruptedError("Index generation changed")
    if not models_only:
        atomic(dest,encoded)
        if retain:
            _last_document().put(dest,result,length)
    return result, key


class LastDocument:
    """One bounded private snapshot. Keys include the content digest and locale."""
    def __init__(self):
        self.lock=threading.Lock()
        self.item=None
    def get(self,destination):
        with self.lock:
            value=self.item
            return value[1] if value and value[0]==destination else None
    def put(self,destination,data,encoded_bytes):
        # Restrict retention even if the per-component cache is disabled.
        if (encoded_bytes>24*1024*1024 or len(data["rows"])>60000 or
                len(data["assets"])+len(data["labels"])>100000):
            return
        with self.lock:
            self.item=destination,data


def assemble(library,objects,labels,cancelled):
    from native import SearchIndex
    rows=library.rows=[]
    terms=library.terms=[]
    references=library.references={}
    paths=library.paths={}
    symbols=library.symbol_references={}
    properties=library.properties={}
    identifiers={key[1] for key in objects if key[0] not in NON_DATA}
    triggers,layout,icons,data,models=[],[],[],[],[]
    for record,source in objects.values():
        if cancelled and cancelled():
            raise InterruptedError("Superseded document")
        domain,ident,klass,component,name,asset,xml,values=record[:8]
        i=len(rows)
        extra=""
        trigger=domain in TRIGGER_GROUP
        if trigger:
            triggers.append(i)
            for value in values:
                symbol,sep,target=value.partition("/")
                if sep and symbol in TRIGGER_GROUP:
                    symbols.setdefault((symbol,target),[]).append(i)
            if len(record)>8 and record[8] and all(labels.get(k) for k in record[8]):
                paths[i]=tuple(labels[k].strip() for k in record[8])
            extra=" ".join([*values,*paths.get(i,())])
        elif domain=="UI":
            layout.append(i)
            paths[i]=tuple(ident.split(" > "))
            extra=" ".join(values)
        elif len(record)>8:
            properties[domain,ident]=tuple(record[8])
            extra=" ".join(record[8])
        if domain not in NON_DATA:
            data.append(i)
        if domain in ("Asset","Model","Button"):
            icons.append(i)
            if domain=="Model" or (domain=="Asset" and ident.lower().endswith(".m3")):
                models.append(i)
        for target in identifiers.intersection(values):
            references.setdefault(target,[]).append(i)
        title=name if domain=="UI" else labels.get(name or f"{domain}/Name/{ident}",name or "")
        origin=source.name
        rows.append((domain,ident,title,klass,origin,asset,xml,component))
        text=" ".join((domain,ident,title,klass,origin,asset,extra))
        if trigger:text+=" "+xml
        terms.append(text.casefold().replace("\\","/"))
    for source,entry,_ in library.assets.values():
        if cancelled and cancelled():
            raise InterruptedError("Superseded document")
        i=len(rows)
        icons.append(i)
        if entry.lower().endswith(".m3"):
            models.append(i)
        path=Path(entry)
        row=("Asset",entry,path.name,path.suffix,source.name,entry,"",entry)
        rows.append(row)
        terms.append((" ".join(row[:6])+" ").casefold().replace("\\","/"))
    index=library.native_index=SearchIndex(terms)
    library.groups={"Все":(range(len(rows)),index)}
    for name,indices in (("Триггеры",triggers),("UI",layout),("Модели и иконки",icons),
                         ("Data",data),("Модели",models)):
        library.groups[name]=(indices,index.subset(indices))


class Library:
    def __init__(self, path, locale="ruRU", cache=CACHE, roots=(), game_cache=CACHE, cancelled=None, watch=None, demand=None):
        with ExitStack() as context:
            active=False
            def large():
                nonlocal active
                if not active:
                    from gc_phase import building
                    context.enter_context(building())
                    active=True
            if os.getenv("SC2_ACCEL_BUILD_SCOPE")=="all":
                large()
            self._open(path,locale,cache,roots,game_cache,cancelled,watch,demand,large)

    def _open(self,path,locale,cache,roots,game_cache,cancelled,watch,demand,large):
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
            if watch:
                watch(source)
            data, key = build(source, locale, self.cache, cancelled=cancelled,_readonly=True,
                              _demand=demand,_large=large)
            if len(data["rows"])+len(objects)>=8192:
                large()
            self.keys[source] = key
            for spec in data["deps"]:
                file = re.search(r"(?:^|,)file:([^,]+)", spec, re.I)
                directories = [source.parent, *map(Path, roots), GAME]
                found = None
                if file:
                    relative = Path(file[1].replace("\\", "/"))
                    if not relative.is_absolute() and ".." not in relative.parts:
                        for candidate in (p for d in directories for p in (d/relative, d/relative.name)):
                            if candidate.exists():
                                found=candidate.resolve()
                                break
                            if watch:
                                watch(candidate)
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
                anchor = (row[0],row[1],row[3],row[8]) if row[0]=="UI" else (row[0],row[1])
                objects[anchor] = (row, source)
            self.warnings.extend(data["warnings"])
            self.layers.append(source)
            active.remove(source)
            visited.add(source)

        from casc import catalog_root, relative_mod
        casc_root = catalog_root(game_cache,locale)
        visit(self.path)
        if os.getenv("SC2_ACCEL_FUSE_ROWS","1")=="1":
            assemble(self,objects,labels,cancelled)
        else:
            self._assemble(objects,labels,cancelled)
        self._query_context=threading.local()
        self.search = lru_cache(maxsize=128)(self._search)

    def _assemble(self,objects,labels,cancelled):
        self.rows = []
        self.references = {}
        self.paths = {}
        self.symbol_references = {}
        self.properties = {}
        identifiers = {k[1] for k in objects if k[0] not in NON_DATA}
        extras = {}
        for record,source in objects.values():
            if cancelled and cancelled():
                raise InterruptedError("Superseded document")
            domain,ident,klass,component,name,asset,xml,values = record[:8]
            i = len(self.rows)
            if domain in TRIGGER_GROUP:
                for value in values:
                    symbol,sep,target = value.partition("/")
                    if sep and symbol in TRIGGER_GROUP:
                        self.symbol_references.setdefault((symbol,target),[]).append(i)
                if len(record)>8 and record[8] and all(labels.get(k) for k in record[8]):
                    self.paths[i] = tuple(labels[k].strip() for k in record[8])
                extras[i] = " ".join([*values,*self.paths.get(i,())])
            elif domain=="UI":
                self.paths[i]=tuple(ident.split(" > "))
                extras[i] = " ".join(values)
            elif len(record)>8:
                self.properties[domain,ident] = tuple(record[8])
                extras[i] = " ".join(record[8])
            for target in identifiers.intersection(values):
                self.references.setdefault(target, []).append(i)
            default = f"{domain}/Name/{ident}"
            title = name if domain=="UI" else labels.get(name or default, name or "")
            self.rows.append((domain, ident, title, klass, source.name, asset, xml, component))
        for _, (source, entry, _) in self.assets.items():
            self.rows.append(("Asset", entry, Path(entry).name, Path(entry).suffix, source.name, entry, "", entry))
        self.terms = [(" ".join(row[:6]) + " " + extras.get(i,"") +
                       (" " + row[6] if row[0] in TRIGGER_GROUP else "")).casefold().replace("\\", "/")
                      for i,row in enumerate(self.rows)]
        from native import SearchIndex
        self.native_index = SearchIndex(self.terms)
        self.groups = {"Все": (range(len(self.rows)), self.native_index)}
        for name, domains in (("Триггеры", TRIGGER_GROUP), ("UI", {"UI"}), ("Модели и иконки", {"Asset","Model","Button"}),
                              ("Data", None)):
            indices = [i for i,row in enumerate(self.rows)
                       if (row[0] in domains if domains else row[0] not in NON_DATA)]
            self.groups[name] = (indices, self.native_index.subset(indices))
        models = [i for i,row in enumerate(self.rows)
                  if row[0] == "Model" or (row[0] == "Asset" and row[1].lower().endswith(".m3"))]
        self.groups["Модели"] = (models, self.native_index.subset(models))

    def interactive_search(self,query,group,cancelled):
        # The cache key must not retain a picker or a generation callback.
        self._query_context.cancelled=cancelled
        try:
            return self.search(query,group)
        finally:
            del self._query_context.cancelled

    def _search(self, query, group="Все", limit=400):
        terms = query.casefold().replace("\\","/").split()
        indices, index = self.groups[group]
        if not terms:
            return list(indices[:limit])
        positions=index.positions(terms,limit,cancelled=getattr(self._query_context,"cancelled",None))
        return [indices[i] for i in positions]

    def usages(self, row):
        if row[0] in TRIGGER_GROUP:
            return self.symbol_references.get(row[:2],[])
        return self.references.get(row[1],[])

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
            budget.checkpoint()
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
            budget.checkpoint()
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
