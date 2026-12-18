"""Read-only, optional OS cache hints for a newly launched Editor. No editor API calls."""
import ctypes as c
from dataclasses import dataclass
import os
from pathlib import Path
import stat
import threading
import time

from archive_identity import local
from opening_io import EXCLUDE, MIB
from project_paths import GAME

PAGE = 4096
MAX_MAP = 8*MIB
SMALL = 2*MIB
MAX_LIST = 2*MIB
MAX_ENTRIES = 4096
MAX_TARGETS = 512
CORE = ("DocumentHeader","DocumentInfo","MapInfo","Preload.xml","MapScript.galaxy",
        "Triggers","Objects","Regions","Attributes","(listfile)")
FIRST = {"Triggers": ("Triggers","MapScript.galaxy"), "Terrain": ("t3Terrain.xml","Objects"),
         "AI": ("MapScript.galaxy","Triggers"), "Overview Manager": ("MapInfo","Objects"),
         "Import": ("(listfile)",), "Cutscenes": ("Objects",)}
EXT = {"UI":(".sc2layout",), "Data":(".xml",), "Text":(".txt",),
       "Cutscenes":(".sc2cutscene",), "AI":(".galaxy",)}
# StormLib x64 SFileInfoClass. ByteOffset is relative to the MPQ header.
HEADER, OFFSET, PACKED = 5,49,52


@dataclass(frozen=True)
class Plan:
    regions: tuple
    matched: int
    selected: int


def schedule(size, entries, limit=MAX_MAP):
    """Select whole entry ranges in priority order, then merge adjacent pages."""
    if size<=0 or limit<PAGE:
        raise ValueError("invalid input size")
    pages=set()
    used=selected=matched=0
    for start,length in entries:
        if start<0 or length<0 or start+length>size:
            raise ValueError("archive boundary")
        if not length:
            continue
        matched+=1
        if length>limit:
            continue
        new=set(range(start//PAGE,(start+length-1)//PAGE+1))-pages
        cost=sum(min(PAGE,size-i*PAGE) for i in new)
        if used+cost>limit:
            continue
        used+=cost
        pages.update(new)
        selected+=1
    regions=[]
    for page in sorted(pages):
        start=page*PAGE
        length=min(size-start,PAGE)
        if regions and sum(regions[-1])==start:
            regions[-1]=(regions[-1][0],regions[-1][1]+length)
        else:
            regions.append((start,length))
    return Plan(tuple(regions),matched,selected)


def wanted(names,module):
    """Paths are only used inside this archive. Never follow file: or bnet: links."""
    def order(name):
        s=name.casefold()
        if s.endswith(EXT.get(module,())) or (module=="Terrain" and s.startswith("t3")):
            return 0
        if s.endswith((".xml",".txt",".galaxy",".sc2layout",".sc2cutscene")):
            return 1
        return 2
    seen=set()
    for name in (*FIRST.get(module,()),*CORE,*sorted(names,key=order)):
        key=name.casefold()
        if key in seen or not name or len(name.encode("utf8"))>258 or "\0" in name:
            continue
        if name not in CORE and name not in FIRST.get(module,()) and order(name)==2:
            continue
        seen.add(key)
        yield name
        if len(seen)>=MAX_TARGETS:
            break


def _number(api,handle,field,kind):
    value=kind()
    if not api.SFileGetFileInfo(handle,field,c.byref(value),c.sizeof(value),None):
        raise ValueError("unsupported archive metadata")
    return value.value


def mpq_plan(path,size,module,expired):
    import archive
    from archive_manifest import _api
    api=_api()
    with archive.opened(path) as handle:
        header=_number(api,handle,HEADER,c.c_uint64)
        if header+32>size:
            raise ValueError("header outside archive")
        def span(name):
            item=c.c_void_p()
            if not api.SFileOpenFileEx(handle,name.replace("/","\\").encode("utf8"),0,c.byref(item)):
                return None
            try:
                if name=="(listfile)":
                    high=c.c_uint32()
                    length=api.SFileGetFileSize(item,c.byref(high))
                    if high.value or length>MAX_LIST:
                        raise ValueError("oversized file list")
                offset=_number(api,item,OFFSET,c.c_uint64)
                packed=_number(api,item,PACKED,c.c_uint32)
                if header+offset+packed>size:
                    raise ValueError("invalid compressed range")
                return header+offset,packed
            finally:
                api.SFileCloseFile(item)
        if not span("(listfile)"):
            raise ValueError("missing file list")
        names=archive.read_open(handle,"(listfile)").decode("utf-8-sig").splitlines()
        if len(names)>MAX_ENTRIES:
            raise ValueError("too many entries")
        tail=min(128*1024,size)
        entries=[(header,32),(size-tail,tail)]
        for name in wanted(names,module):
            if expired():
                raise TimeoutError("map read cancelled")
            entry=span(name)
            if entry:
                entries.append(entry)
        return schedule(size,entries)


def _same(before,after):
    return (os.path.samestat(before,after) and before.st_size==after.st_size and
            before.st_mtime_ns==after.st_mtime_ns)


def read_map(path,module,stop,seconds=2.0):
    path=Path(path)
    if path.suffix.casefold() not in (".sc2map",".sc2mod") or not local(path):
        return dict(status="skipped",bytes=0)
    info=path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_file_attributes & EXCLUDE or not info.st_size:
        return dict(status="skipped",bytes=0)
    deadline=time.monotonic()+seconds
    def expired():
        return stop.is_set() or time.monotonic()>=deadline
    if expired():
        return dict(status="cancelled",bytes=0)
    total=0
    with path.open("rb",buffering=0) as stream:
        if not _same(info,os.fstat(stream.fileno())):
            return dict(status="changed",bytes=0)
        if info.st_size<=SMALL:
            plan=Plan(((0,info.st_size),),0,0)
        else:
            plan=mpq_plan(path,info.st_size,module,expired)
        if info.st_size>SMALL and not _same(info,path.lstat()):
            return dict(status="changed",bytes=0)
        buf=memoryview(bytearray(min(info.st_size,MIB)))
        for start,count in plan.regions:
            stream.seek(start)
            while count:
                if expired():
                    return dict(status="cancelled",bytes=total)
                got=stream.readinto(buf[:count])
                if not got:
                    return dict(status="short",bytes=total)
                total+=got
                count-=got
        if not _same(info,os.fstat(stream.fileno())) or not _same(info,path.lstat()):
            return dict(status="changed",bytes=total)
    return dict(status="complete",bytes=total,regions=len(plan.regions),
                matched=plan.matched,selected=plan.selected)


class Startup:
    def __init__(self,log):
        self.log=log
        self.stop=threading.Event()
        self.jobs=[]

    def start(self,path,module,features,workers):
        tasks=[]
        if path and "map-open" in features:
            tasks.append(("map",lambda:read_map(path,module,self.stop)))
        if "startup-index" in features and os.getenv("SC2_V13_PRELOAD","1")=="1":
            from session13 import read_group
            for kind in ("index","runtime"):
                tasks.append((kind,lambda k=kind:dict(bytes=read_group(GAME,k,self.stop))))
        if not tasks:
            return
        lock=threading.Lock()
        def consume():
            while not self.stop.is_set():
                with lock:
                    if not tasks:
                        return
                    key,work=tasks.pop(0)
                begin=time.perf_counter()
                cpu=time.thread_time()
                try:
                    result=work()
                except (ValueError,OSError,RuntimeError,MemoryError,ImportError,AttributeError) as err:
                    result=dict(status="unavailable",error=type(err).__name__)
                self.log("startup18-"+key,elapsed=time.perf_counter()-begin,
                         thread_cpu=time.thread_time()-cpu,**result)
        lanes=min(len(tasks),workers,2)
        for _ in range(lanes):
            job=threading.Thread(target=consume,daemon=True,name="SC2 read ahead")
            try:
                job.start()
            except RuntimeError:
                self.log("startup18-unavailable")
                break
            self.jobs.append(job)

    def close(self,timeout=0):
        end=time.monotonic()+timeout
        for job in self.jobs:
            job.join(max(0,end-time.monotonic()))
        self.stop.set()
