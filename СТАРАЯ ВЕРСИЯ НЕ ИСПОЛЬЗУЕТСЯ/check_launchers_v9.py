from pathlib import Path
import ctypes as c
from ctypes import wintypes as w
import json
import os
import shutil
import subprocess
import sys
import time
import uuid
import win32event
import win32process

package=Path(__file__).resolve().parent
base=package/'.work'
base.mkdir(exist_ok=True)
directory=base/('launcher-smoke-'+uuid.uuid4().hex)
directory.mkdir()
exe=directory/'SC2 Editor Acceleration.exe'
shutil.copyfile(package/exe.name,exe)
(directory/'editor_start.py').write_text("""from pathlib import Path
import ctypes as c, json, os, sys
from ctypes import wintypes as w
user=c.windll.user32
user.GetThreadDesktop.argtypes=[w.DWORD]
user.GetThreadDesktop.restype=w.HANDLE
user.GetUserObjectInformationW.argtypes=[w.HANDLE,c.c_int,c.c_void_p,w.DWORD,c.POINTER(w.DWORD)]
name=c.create_unicode_buffer(256)
need=w.DWORD()
desk=user.GetThreadDesktop(c.windll.kernel32.GetCurrentThreadId())
assert user.GetUserObjectInformationW(desk,2,name,c.sizeof(name),c.byref(need))
out=Path(os.environ['SC2_LAUNCHER_TEST_RECEIPT'])
out.write_text(json.dumps({'args':sys.argv[1:],'parallel':os.getenv('SC2_ACCEL_PARALLEL_CATALOG'),'boost':os.getenv('SC2_ACCEL_BOOST_OPEN'),'desktop':name.value}),'utf8')
""",encoding='utf8')
user=c.WinDLL('user32',use_last_error=True)
user.CreateDesktopW.argtypes=[w.LPCWSTR,w.LPCWSTR,c.c_void_p,w.DWORD,w.DWORD,c.c_void_p]
user.CreateDesktopW.restype=w.HANDLE
user.CloseDesktop.argtypes=[w.HANDLE]
desktop_name='SC2CpuLauncherSmoke-'+uuid.uuid4().hex
desk=user.CreateDesktopW(desktop_name,None,None,0,0x10000000,None)
if not desk:raise c.WinError(c.get_last_error())
rows=[]
try:
    test_map=str(directory/'Fixture with spaces.SC2Map')
    warm=directory/'SC2 Editor Warm Start.exe'
    shutil.copyfile(package/warm.name,warm)
    cases=[(exe,[],[],False),
           (exe,['--no-boost-open',test_map],[test_map],False),
           (warm,['--no-boost-open','--module','Terrain'],['--warm','--module','Terrain'],False),
           (exe,['--no-boost-open','--boost-open'],[],False),
           (warm,['--boost-open','--no-boost-open'],['--warm'],False),
           (exe,['--module','Text'],['--module','Text'],False),
           (exe,['--boost-open','--module','Terrain',test_map],['--module','Terrain',test_map],False),
           (warm,['--boost-open','--parallel-catalog','--module','UI',test_map],['--warm','--module','UI',test_map],True),
           (exe,['--module','UI'],['--module','UI'],False),
           (exe,['--module','Triggers',test_map],['--module','Triggers',test_map],False),
           (exe,['--warm','--parallel-catalog',test_map],['--warm',test_map],True),
           (warm,[],['--warm'],False),
           (warm,['--module','Data'],['--warm','--module','Data'],False),
           (warm,['--parallel-catalog','--module','UI',test_map],['--warm','--module','UI',test_map],True)]
    for i,(program,given,args,enabled) in enumerate(cases):
        receipt=directory/(str(i)+'.json')
        env=dict(os.environ,SC2_LAUNCHER_TEST_RECEIPT=str(receipt))
        env.pop('SC2_ACCEL_PARALLEL_CATALOG',None)
        env.pop('SC2_ACCEL_BOOST_OPEN',None)
        si=win32process.STARTUPINFO()
        si.lpDesktop='WinSta0\\'+desktop_name
        proc,thr,pid,tid=win32process.CreateProcess(str(program),subprocess.list2cmdline([str(program),*given]),None,None,False,subprocess.CREATE_NO_WINDOW,env,str(directory),si)
        thr.Close()
        try:
            if win32event.WaitForSingleObject(proc,10000)!=win32event.WAIT_OBJECT_0:
                win32process.TerminateProcess(proc,1)
                raise TimeoutError('Test launcher timeout')
            assert win32process.GetExitCodeProcess(proc)==0
        finally:proc.Close()
        end=time.monotonic()+15
        while not receipt.exists() and time.monotonic()<end:time.sleep(.05)
        value=json.loads(receipt.read_text('utf8'))
        assert value['args']==args and value['parallel']==('1' if enabled else None) and value['desktop']==desktop_name
        expected=None
        for flag in given:
            if flag in ('--boost-open','--no-boost-open'):expected='1' if flag=='--boost-open' else '0'
        assert value['boost']==expected
        rows.append(value)
finally:
    user.CloseDesktop(desk)
(base/'launcher-smoke.json').write_text(json.dumps(rows,ensure_ascii=False,indent=2),encoding='utf8')
print('All',len(rows),'launcher modes passed on a private desktop.')
