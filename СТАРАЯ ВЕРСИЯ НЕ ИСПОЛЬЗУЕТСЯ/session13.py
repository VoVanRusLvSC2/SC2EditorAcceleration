"""Lifetime monitor of a single normal Editor launch. No input or automatic tab changes."""
import os
from pathlib import Path
import threading
import time

from direct_open import FLAGS
from project_paths import GAME

ALIASES = {"Триггеры":"Triggers", "Данные":"Data", "Текст":"Text",
           "Интерфейс":"UI", "Рельеф":"Terrain", "Импорт":"Import",
           "Кат-сцены":"Cutscenes", "ИИ":"AI", "Обзор":"Overview Manager"}


def module_name(title):
    name, sep, _ = title.partition(" - ")
    if not sep or not title.endswith(" - StarCraft II Editor"):
        return None
    return name if name in FLAGS else ALIASES.get(name)


def installed_inputs(root, role):
    if role=="index":
        yield from sorted((root/"SC2Data/data").glob("??????????.idx"))[:32]
    elif role=="runtime":
        for name in ("icuuc52.dll","icuin52.dll","icudt52.dll"):
            yield root/"Support64"/name


def read_group(root, role, cancel):
    from archive_identity import local
    from opening_io import EXCLUDE, MIB
    import stat
    deadline=time.monotonic()+1.5
    total=0
    buf=memoryview(bytearray(256*1024))
    if not local(root):
        return 0
    for path in installed_inputs(root,role):
        if cancel.is_set() or time.monotonic()>=deadline:
            break
        try:
            info=path.lstat()
            if (not stat.S_ISREG(info.st_mode) or info.st_file_attributes & EXCLUDE
                    or info.st_size>16*MIB-total or not path.resolve().is_relative_to(root)):
                continue
            with path.open("rb",buffering=0) as stream:
                left=info.st_size
                while left and not cancel.is_set() and time.monotonic()<deadline:
                    n=stream.readinto(buf[:left])
                    if not n:
                        break
                    total+=n
                    left-=n
        except OSError:
            continue
    return total


def warm_install(log):
    cancel=threading.Event()
    def work(role):
        try:
            start=time.perf_counter()
            amount=read_group(GAME,role,cancel)
            log("installation-read",group=role,bytes=amount,elapsed=time.perf_counter()-start)
        except (OSError,ValueError,MemoryError,ImportError):
            log("installation-read-unavailable",group=role)
    if os.getenv("SC2_V13_PRELOAD","1")=="1":
        for role in ("index","runtime"):
            try:
                threading.Thread(target=work,args=(role,),daemon=True,name="V16-"+role).start()
            except RuntimeError:
                break
    return cancel


def start_report():
    if os.getenv("SC2_V13_REPORT","1")=="0":
        return
    try:
        folder=Path(__file__).resolve().parent/"V16 Reports"
        folder.mkdir(exist_ok=True)
        stem=time.strftime("%Y%m%d-%H%M%S")+"-"+str(os.getpid())
        os.environ.setdefault("SC2_ACCEL_LAUNCH_LOG",str(folder/(stem+".jsonl")))
        os.environ["SC2_V13_MARKS"]=str(folder/(stem+".csv"))
    except OSError:
        pass


class Observations:
    def __init__(self,started,log,identify=module_name):
        self.identify=identify
        self.started=started
        self.log=log
        self.current=None
        self.replied=False
        self.seen=set()

    def visit(self,hwnd,title,now,probe):
        name=self.identify(title)
        if not name:
            return False
        key=(hwnd,title)
        if key!=self.current:
            self.current=key
            self.began=now
            self.replied=False
            self.log("window-seen",module=name,first=name not in self.seen,
                     sinceLaunchMs=round((now-self.started)*1000))
        if not self.replied and probe(hwnd,title):
            self.replied=True
            at=time.perf_counter()
            self.log("window-replied",module=name,first=name not in self.seen,
                     sinceLaunchMs=round((at-self.started)*1000),sinceSeenMs=round((at-self.began)*1000))
            self.seen.add(name)
        return self.replied


def monitor(pid,started,log,target=None,module=None,*,identify=module_name):
    import win32api
    import win32event
    import modules as win
    import picker_windows as ui
    try:
        handle=win32api.OpenProcess(0x100000,False,pid)
    except win32api.error:
        log("session-gone")
        return
    state=Observations(started,log,identify)
    try:
        if os.getenv("SC2_V13_REPORT","1")=="0":
            win32event.WaitForSingleObject(handle,win32event.INFINITE)
            return
        interval=100
        while win32event.WaitForSingleObject(handle,interval)==win32event.WAIT_TIMEOUT:
            try:
                hwnd=ui.foreground()
                if not hwnd or ui.pid_of(hwnd)!=pid:
                    interval=300
                    continue
                title=ui.caption(hwnd)
                if target and (win.map_caption(title)!=target or module_name(title)!=module):
                    interval=90
                    continue
                ready=state.visit(hwnd,title,time.perf_counter(),win.responsive_document)
                interval=200 if ready else 90
            except OSError:
                interval=300
    finally:
        handle.Close()
        log("session-ended",modules=sorted(state.seen))
