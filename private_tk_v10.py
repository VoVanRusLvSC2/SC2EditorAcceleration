"""Launch *only* a CPU/Tk test process on a new non-interactive Win32 desktop."""
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import uuid
import win32event
import win32process
from check_launchers_v10 import user

def check_desktop(expected):
    assert expected.startswith("SC2TkTest-") and len(expected)==42
    user.GetThreadDesktop.argtypes=[w.DWORD]
    user.GetThreadDesktop.restype=w.HANDLE
    user.GetUserObjectInformationW.argtypes=[w.HANDLE,c.c_int,c.c_void_p,w.DWORD,c.POINTER(w.DWORD)]
    name=c.create_unicode_buffer(256)
    need=w.DWORD()
    handle=user.GetThreadDesktop(c.windll.kernel32.GetCurrentThreadId())
    assert user.GetUserObjectInformationW(handle,2,name,c.sizeof(name),c.byref(need))
    if name.value!=expected:
        raise RuntimeError("The test desktop is not active on this thread")

def launch(script,output,*arguments,timeout=240):
    filename=Path(script).resolve(strict=True)
    if filename.parent!=Path(__file__).parent.resolve() or filename.name not in (
            "bench_v10_delivery.py","bench_v10_tk.py","check_tk_v10.py","bench_v10_branch.py","bench_v10_branch_pair.py","bench_v10_window_pair.py"):
        raise ValueError(filename)
    desktop="SC2TkTest-"+uuid.uuid4().hex
    handle=user.CreateDesktopW(desktop,None,None,0,0x10000000,None)
    if not handle:raise c.WinError(c.get_last_error())
    try:
        startup=win32process.STARTUPINFO()
        startup.lpDesktop="WinSta0\\"+desktop
        env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_ACCEL_","SC2_CATALOG_"))}
        command=sp.list2cmdline([sys.executable,"-B","-X","utf8",str(filename),
                               "--child",desktop,str(output.resolve()),*map(str,arguments)])
        process,thread,_,_=win32process.CreateProcess(sys.executable,command,None,None,False,
                                        sp.CREATE_NO_WINDOW,env,str(filename.parent),startup)
        thread.Close()
        try:
            if win32event.WaitForSingleObject(process,timeout*1000)!=win32event.WAIT_OBJECT_0:
                win32process.TerminateProcess(process,1)
                raise TimeoutError(filename)
            code=win32process.GetExitCodeProcess(process)
            if code:
                path=output/"failure.txt"
                if not path.is_file():path=output/"stderr.log"
                raise RuntimeError((code,path.read_text("utf8")[-1800:] if path.is_file() else ""))
        finally:
            process.Close()
    finally:
        user.CloseDesktop(handle)
