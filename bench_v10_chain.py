"""Time the actual launcher up to a Python CPU model search on an offline copy.

Only the inert editor_start.py below is present at the launcher location.
No Editor process, Tk window or device is created.
"""
import argparse
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import time
import uuid
import win32event
import win32process
import core
from casc import catalog_root
from check_launchers_v10 import user,BINARY,version
from bench_v10_profile import OUT,utc,digest,save
from bench_v10_pairs import stats
from bench_v10_map import file_hash

STUB=r'''import time
entry=time.perf_counter()
import os,sys,io,json,traceback
output=os.environ["SC2_TEST_OUTPUT"]
try:
    assert sys.argv[1:3]==["--module","Text"] and len(sys.argv)==4
    import boot_cpu_worker as cpu
    cpu.entry=entry
    buf=io.StringIO()
    sys.stdout=buf
    cpu.main(os.environ["SC2_TEST_CODE"],sys.argv[3],"default")
    result=json.loads(buf.getvalue())
    result["entry"]=entry
    result["imported"]=sys.modules["model_picker"].__file__
    result["version"]=list(sys.version_info[:2])
    import ctypes as c
    from ctypes import wintypes as w
    u=c.windll.user32
    u.GetThreadDesktop.argtypes=[w.DWORD]
    u.GetThreadDesktop.restype=w.HANDLE
    u.GetUserObjectInformationW.argtypes=[w.HANDLE,c.c_int,c.c_void_p,w.DWORD,c.POINTER(w.DWORD)]
    name=c.create_unicode_buffer(256)
    need=w.DWORD()
    desk=u.GetThreadDesktop(c.windll.kernel32.GetCurrentThreadId())
    assert u.GetUserObjectInformationW(desk,2,name,c.sizeof(name),c.byref(need))
    result["desktop"]=name.value
    mem=c.c_size_t()
    result["cpu_ms"]=time.process_time()*1000
except BaseException:
    result={"error":traceback.format_exc()}
with open(output+".tmp","x",encoding="utf8") as f:json.dump(result,f)
os.replace(output+".tmp",output)
'''

def copy_cpu(build,dest):
    launch=dest/"wrapper"
    modules=dest/"code"
    launch.mkdir(parents=True)
    (modules/"bin").mkdir(parents=True)
    (modules/".work").mkdir()
    shutil.copyfile(build/BINARY["fast"],launch/BINARY["fast"])
    for f in build.glob("*.py"):
        if f.name in ("editor_start.py","panel.py") or f.name.startswith(("bench","test","check_")):
            continue
        shutil.copyfile(f,modules/f.name)
    for f in (build/"bin").glob("SC2*.dll"):
        shutil.copyfile(f,modules/"bin"/f.name)
    paths=build/".work/local-paths.json"
    if paths.is_file():shutil.copyfile(paths,modules/".work"/paths.name)
    shutil.copyfile("boot_cpu_worker.py",launch/"boot_cpu_worker.py")
    (launch/"editor_start.py").write_text(STUB,"utf8")
    return launch,modules

def execute(pair,desk,doc,cache):
    wrapper,code=pair
    assert (wrapper/"editor_start.py").read_text("utf8")==STUB
    assert digest(wrapper/"boot_cpu_worker.py")==digest("boot_cpu_worker.py")
    executable=wrapper/BINARY["fast"]
    result=wrapper/(uuid.uuid4().hex+".json")
    env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_ACCEL_","SC2_CATALOG_"))}
    env.update(SC2_ACCEL_CACHE=str(cache),SC2_TEST_OUTPUT=str(result),SC2_TEST_CODE=str(code))
    si=win32process.STARTUPINFO()
    si.lpDesktop="WinSta0\\"+desk
    command=sp.list2cmdline([str(executable),"--module","Text",str(doc)])
    origin=time.perf_counter()
    process,thread,_,_=win32process.CreateProcess(str(executable),command,None,None,False,
                                                 sp.CREATE_NO_WINDOW,env,str(wrapper),si)
    thread.Close()
    try:
        if win32event.WaitForSingleObject(process,15000)!=win32event.WAIT_OBJECT_0:
            win32process.TerminateProcess(process,1)
            raise TimeoutError("Isolated launcher did not exit")
        assert win32process.GetExitCodeProcess(process)==0
    finally:
        process.Close()
    while not result.exists():
        if time.perf_counter()-origin>90:
            raise TimeoutError(wrapper)
        time.sleep(.025)
    values=json.loads(result.read_text("utf8"))
    if "error" in values:raise RuntimeError(values["error"])
    assert values.pop("desktop")==desk and values.pop("version")==[3,11]
    assert Path(values.pop("imported")).resolve()==code/"model_picker.py"
    launch=(values.pop("entry")-origin)*1000
    assert launch>=0
    for field in ("command","verified","picker","local","first","ready","can_create","verify_start"):
        values[field]+=launch
    values.pop("preloaded")
    return dict(python=launch,**values)

def run(name,base,target,fixtures,cache_path,pairs,reverse):
    dest=OUT/name
    dest.mkdir(parents=True)
    root=(Path(".work")/name).resolve()
    root.mkdir(parents=True)
    builds=(base,target)
    participants=[copy_cpu(b,root/str(i)) for i,b in enumerate(builds)]
    cache=root/"cache"
    sources=catalog_root(cache_path)/"model-index-v2"
    assert sources.is_dir()
    shutil.copytree(sources,catalog_root(cache)/"model-index-v2")
    meta=dict(start=utc(),pairs=pairs,reverse=reverse,
              script=digest("boot_cpu_worker.py"),builds=[
              {f:digest(b/f) for f in (BINARY["fast"],"bin/SC2EditorAccelerator.dll","native.py",
                         "launch_cache.py","core.py","model_catalog.py","archive_identity.py","archive_manifest.py")
                         if (b/f).is_file()} for b in builds])
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    desk="SC2Chain-"+uuid.uuid4().hex
    handle=user.CreateDesktopW(desk,None,None,0,0x10000000,None)
    if not handle:raise c.WinError(c.get_last_error())
    trials=[]
    marks=("python","can_create","first","ready","local","picker","verified")
    try:
        hashes=json.loads((OUT/"environment.json").read_text("utf8"))["sources"]
        for title in ("DustlineJunction","DangerZone"):
            src=fixtures/(title+".SC2Map")
            doc=root/src.name
            assert file_hash(src)==hashes[src.name]
            shutil.copyfile(src,doc)
            key=core.fingerprint(doc,"ruRU")
            initial=[execute(part,desk,doc,cache) for part in participants]
            assert initial[0]["result"]==initial[1]["result"]
            for i in range(pairs):
                for case in (["empty","saved"] if i%2==0 else ["saved","empty"]):
                    for slot in (0,1):
                        arm=slot^((i+int(reverse))&1)
                        if case=="empty":
                            (cache/"model-rows-v1"/(key+".z")).unlink(missing_ok=True)
                        data=execute(participants[arm],desk,doc,cache)
                        assert data["key"]==key and data["result"]==initial[0]["result"]
                        assert data["blocks"]==initial[0]["blocks"]
                        trials.append(dict(scenario=title+"-"+case,n=doc.stat().st_size,width=0,
                                           pair=i,slot=slot,arm=arm,**data))
                print(title,i,flush=True)
                save(dest/"data.csv",trials)
                save(dest/"summary.csv",stats([dict(row,op=k,ms=row[k]) for row in trials for k in marks]))
            assert file_hash(src)==hashes[src.name]==file_hash(doc)
    finally:
        user.CloseDesktop(handle)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("base",type=Path)
    p.add_argument("fixtures",type=Path)
    p.add_argument("cache",type=Path)
    p.add_argument("--target",type=Path,default=Path("."))
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--reverse",action="store_true")
    args=p.parse_args()
    run(args.name,args.base.resolve(),args.target.resolve(),args.fixtures.resolve(),
        args.cache.resolve(),args.pairs,args.reverse)
