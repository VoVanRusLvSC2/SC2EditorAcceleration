"""Use isolated copies of the launchers with ONLY receipt stubs. Never starts SC2."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import time
import uuid
import win32api
import win32event
import win32process
from bench_v10_profile import OUT,digest,utc,save,cpu
from bench_v10_pairs import stats

STUB=r'''import time
entry=time.perf_counter()
import os,sys,json,ctypes as c
from ctypes import wintypes as w
u=c.windll.user32
u.GetThreadDesktop.argtypes=[w.DWORD]
u.GetThreadDesktop.restype=w.HANDLE
u.GetUserObjectInformationW.argtypes=[w.HANDLE,c.c_int,c.c_void_p,w.DWORD,c.POINTER(w.DWORD)]
name=c.create_unicode_buffer(256)
need=w.DWORD()
desk=u.GetThreadDesktop(c.windll.kernel32.GetCurrentThreadId())
assert u.GetUserObjectInformationW(desk,2,name,c.sizeof(name),c.byref(need))
keys=["SC2_ACCEL_PARALLEL_CATALOG","SC2_ACCEL_BOOST_OPEN","TEMP","TMP",
      "SC2_ACCEL_LAUNCH_TICKS","SC2_ACCEL_LAUNCH_HZ"]
data=dict(args=sys.argv[1:],desktop=name.value,entry=entry,cwd=os.getcwd(),script=os.path.basename(__file__),
          version=list(sys.version_info[:2]),utf8=sys.flags.utf8_mode,env={k:os.getenv(k) for k in keys})
p=os.environ["SC2_LAUNCHER_TEST_RECEIPT"]
with open(p+".tmp","x",encoding="utf8") as f:json.dump(data,f)
os.replace(p+".tmp",p)
'''
BINARY={"fast":"SC2 Editor Acceleration.exe","warm":"SC2 Editor Warm Start.exe","classic":"SC2EditorAccelerator.exe"}
user=c.WinDLL("user32",use_last_error=True)
user.CreateDesktopW.argtypes=[w.LPCWSTR,w.LPCWSTR,c.c_void_p,w.DWORD,w.DWORD,c.c_void_p]
user.CreateDesktopW.restype=w.HANDLE
user.CloseDesktop.argtypes=[w.HANDLE]

def version(path):
    info=win32api.GetFileVersionInfo(str(path),"\\")
    return ".".join(str(k) for x in (info["FileVersionMS"],info["FileVersionLS"]) for k in (x>>16,x&65535))

def prepare(build,working):
    working.mkdir(parents=True)
    for name in BINARY.values():
        shutil.copyfile(build/name,working/name)
    for script in ("editor_start.py","direct_open.py","panel.py"):
        (working/script).write_text(STUB,"utf8")
    return working

def sample(desk,working,mode,given,expected=None,*,trace=True):
    exe=working/BINARY[mode]
    output=working/(uuid.uuid4().hex+".json")
    # The only Python entry points present in this folder are the inert stubs.
    for file in ("editor_start.py","direct_open.py","panel.py"):
        assert (working/file).read_text("utf8")==STUB
    env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_ACCEL_","SC2_CATALOG_"))}
    env["SC2_LAUNCHER_TEST_RECEIPT"]=str(output)
    if trace:env["SC2_ACCEL_LAUNCH_LOG"]=str(working/"trace.jsonl")
    startup=win32process.STARTUPINFO()
    startup.lpDesktop="WinSta0\\"+desk
    command=sp.list2cmdline([str(exe),*given])
    before=time.perf_counter()
    proc,thr,pid,tid=win32process.CreateProcess(str(exe),command,None,None,False,
                                                 sp.CREATE_NO_WINDOW,env,str(working),startup)
    thr.Close()
    try:
        if win32event.WaitForSingleObject(proc,15000)!=win32event.WAIT_OBJECT_0:
            win32process.TerminateProcess(proc,1)
            raise TimeoutError("Isolated stub launcher did not exit")
        exited=time.perf_counter()
        assert win32process.GetExitCodeProcess(proc)==0
        used=cpu(w.HANDLE(int(proc)))
    finally:
        proc.Close()
    deadline=before+30
    while not output.is_file() and time.perf_counter()<deadline:
        time.sleep(.01)
    result=json.loads(output.read_text("utf8"))
    assert result["desktop"]==desk
    assert Path(result["cwd"])==working
    direct=len(given)==3 and given[0]=="--module"
    script="editor_start.py" if mode!="classic" else ("direct_open.py" if direct else "panel.py")
    assert result["script"]==script
    if mode!="classic":
        assert result["version"]==[3,11] and result["utf8"]==1
    assert result["args"]==expected,(given,expected,result["args"])
    values=result["env"]
    for name in ("TEMP","TMP"):
        assert Path(values[name])==working/".work/temp"
    assert values["SC2_ACCEL_PARALLEL_CATALOG"]==("1" if "--parallel-catalog" in given else None)
    toggle=None
    for s in given:
        if s in ("--boost-open","--no-boost-open"):toggle="1" if s=="--boost-open" else "0"
    assert values["SC2_ACCEL_BOOST_OPEN"]==toggle
    start=values["SC2_ACCEL_LAUNCH_TICKS"]
    hz=values["SC2_ACCEL_LAUNCH_HZ"]
    if trace:
        launcher=int(start)/int(hz)
        assert before<=launcher<=result["entry"]
    else:
        assert start is None and hz is None
        launcher=before
    return dict(ms=1000*(result["entry"]-before),launcher_ms=1000*(exited-before),
                main_ms=1000*(launcher-before),cpu_ms=used)

def main(name,target,base,pairs,trace):
    dest=OUT/name
    dest.mkdir(parents=True)
    unique=uuid.uuid4().hex
    root=Path(".work").resolve()/("Лаунчеры V10 "+unique)
    desk="SC2LauncherOffline-"+unique
    desktop=user.CreateDesktopW(desk,None,None,0,0x10000000,None)
    if not desktop:raise c.WinError(c.get_last_error())
    meta=dict(start=utc(),trace=trace,builds=[{mode:dict(version=version(b/file),sha=digest(b/file))
                                              for mode,file in BINARY.items()} for b in (base,target)])
    rows=[]
    try:
        work=[prepare(b,root/str(i)) for i,b in enumerate((base,target))]
        for arm,folder in enumerate(work):
            doc=str(folder/"Моя карта [offline] & имя.SC2Map")
            cases=[("fast",[],[]),("warm",[],["--warm"]),("classic",[],[]),("classic",[doc],[doc]),
                   ("classic",["--module","Text",doc],["--module","Text",doc]),
                   ("fast",["--warm","--parallel-catalog",doc],["--warm",doc]),
                   ("warm",["--boost-open","--no-boost-open"],["--warm"]),
                   ("fast",["--no-boost-open","--boost-open"],[]),
                   ("fast",["--no-boost-open",doc],[doc]),
                   ("fast",["--module","Text"],["--module","Text"]),
                   ("fast",["--boost-open","--module","Text",doc],["--module","Text",doc]),
                   ("fast",["--module","UI"],["--module","UI"]),
                   ("fast",["--module","Triggers",doc],["--module","Triggers",doc]),
                   ("fast",["--module","Overview Manager",doc],["--module","Overview Manager",doc]),
                   ("warm",["--module","Data"],["--warm","--module","Data"]),
                   ("warm",["--no-boost-open","--module","Text"],["--warm","--module","Text"]),
                   ("warm",["--boost-open","--parallel-catalog","--module","UI",doc],["--warm","--module","UI",doc]),
                   ("warm",["--parallel-catalog","--module","UI",doc],["--warm","--module","UI",doc]),
                   ("fast",["file with spaces.SC2Map"],[str(folder/"file with spaces.SC2Map")])]
            for i,(mode,given,expected) in enumerate(cases):
                sample(desk,folder,mode,given,expected,trace=bool(i%2))
            print("stub checks",arm,len(cases),flush=True)
        meta["casesPerArm"]=len(cases)
        for pair in range(pairs):
            modes=list(BINARY)
            for i in range(len(modes)):
                mode=modes[(i+pair)%len(modes)]
                for slot in (0,1):
                    arm=slot^(pair&1)
                    folder=work[arm]
                    path=str(folder/"Sample.SC2Map")
                    given=["--module","UI",path]
                    expected=(["--warm"] if mode=="warm" else [])+given
                    result=sample(desk,folder,mode,given,expected,trace=trace)
                    rows.append(dict(scenario=mode,op="python",n=1,width=0,pair=pair,slot=slot,arm=arm,**result))
            save(dest/"data.csv",rows)
            save(dest/"summary.csv",stats([dict(r,op=k,ms=r[k]) for r in rows for k in (("ms","launcher_ms","main_ms") if trace else ("ms","launcher_ms"))]))
    finally:
        user.CloseDesktop(desktop)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("base",type=Path)
    p.add_argument("target",type=Path)
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--no-trace",action="store_true")
    args=p.parse_args()
    main(args.name,args.target.resolve(),args.base.resolve(),args.pairs,not args.no_trace)
