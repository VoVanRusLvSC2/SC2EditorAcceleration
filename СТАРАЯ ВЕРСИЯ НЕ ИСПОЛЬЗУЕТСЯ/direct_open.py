"""Original Galaxy Editor startup switches for opening a document in a module."""
from pathlib import Path
import os
import subprocess
import sys
import time
from project_paths import GAME

FLAGS = {"Terrain":"modterrain", "Triggers":"modtrigger", "Data":"moddata",
         "Text":"modtext", "Import":"modimport", "AI":"modai", "UI":"modui",
         "Cutscenes":"modcutscene", "Overview Manager":"modoverview"}


def command(document, module):
    path = Path(document).resolve(strict=True)
    if path.suffix.casefold() not in (".sc2map",".sc2mod"):
        raise ValueError("Выберите карту SC2Map или мод SC2Mod.")
    exe = (GAME/"Support64/SC2Editor_x64.exe").resolve(strict=True)
    return [str(exe), "-product","SC2","-loadfile",str(path),"-"+FLAGS[module]]


def launch(document,module):
    args = command(document,module)
    process = subprocess.Popen(args,cwd=Path(args[0]).parent)
    launch_picker(process.pid,document)
    return process


def launch_picker(pid, document, receipt=None, session=None):
    temp = Path(__file__).parent/".work/temp"
    temp.mkdir(parents=True,exist_ok=True)
    env = dict(os.environ,TMP=str(temp),TEMP=str(temp))
    args = [sys.executable, "-X","utf8",str(Path(__file__).with_name("model_picker.py")),
            "--pid",str(pid),str(Path(document).resolve(strict=True))]
    if receipt is not None:
        import re
        name = receipt["instanceId"]
        if pid != receipt["pid"] or not re.fullmatch(r"\{[a-fA-F0-9-]{36}\}",name):
            raise ValueError("Некорректный экземпляр фонового редактора")
        import win32process
        info = win32process.STARTUPINFO()
        info.lpDesktop = "WinSta0\\SC2Native-"+name
        args.extend(["--private","--caption","Seed.SC2Map" if Path(document).suffix.lower()==".sc2map" else "Seed.SC2Mod"])
        if session is not None:
            args.extend(["--session",str(session),"--instance",name])
        process, thread, _, _ = win32process.CreateProcess(
            sys.executable, subprocess.list2cmdline(args), None, None, False,
            subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS,
            env, str(Path(__file__).parent), info)
        thread.Close()
        return process
    return subprocess.Popen(args,cwd=Path(__file__).parent,env=env,
                            creationflags=subprocess.CREATE_NO_WINDOW|subprocess.BELOW_NORMAL_PRIORITY_CLASS)


def warm_launched_windows(process, document, preferred, stop):
    from modules import frames, kernel, thread_desk, window_module, active_frame, map_caption
    desk = thread_desk(kernel.GetCurrentThreadId())
    filename = Path(document).name.casefold()

    def document_active():
        return any(map_caption(title)==filename and active_frame(hwnd)
                   for hwnd,title in frames(desk,process.pid))

    deadline = time.monotonic()+180
    while not stop.is_set() and process.poll() is None and not document_active():
        if time.monotonic() >= deadline:
            raise RuntimeError("Не удалось подтвердить окно выбранной карты.")
        stop.wait(.2)
    if stop.is_set() or process.poll() is not None:
        return []
    names = window_module(desk,process.pid)
    opened = []
    for name in [n for n in names if n != preferred]+([preferred] if preferred in names else []):
        if stop.is_set() or process.poll() is not None or not document_active():
            break
        window_module(desk,process.pid,name)
        opened.append(name)
    return opened

if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("--module", choices=tuple(FLAGS),required=True)
    parser.add_argument("map",type=Path)
    args = parser.parse_args()
    launch(args.map,args.module)
