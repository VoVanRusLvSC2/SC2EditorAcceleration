"""Only from the explicit all-windows benchmark. Never closes an Editor."""
from pathlib import Path
import ctypes as c
import time
import os
from statistics import median
import win32api
import win32event
import modules as win
import picker_windows as ui
from workload import editor_activity
from warm_windows import WarmWindows
from compare13 import trial,command,ORDER

WINDOWS=("Triggers","Data","UI","Cutscenes","Import","AI","Overview Manager","Terrain","Text")
FIRST=("Text","Text","Triggers","Triggers")


def sample(frame,module):
    required={"Triggers":{18},"Data":{1025},"UI":{18},"Cutscenes":{25,26}}.get(module,set())
    counts=[]
    controls=ui.children(frame)
    if not controls:
        return None
    for child in controls:
        msg={"SysTreeView32":0x1105,"SysListView32":0x1004}.get(ui.cls(child))
        if not msg:
            continue
        v=c.c_size_t()
        if not win.send_timeout(child,msg,0,0,2,100,c.byref(v)):
            return None
        counts.append((ui.control_id(child),v.value))
    if not required.issubset({k for k,n in counts}):
        return None
    if module=="Cutscenes" and not any(k==25 and n>0 for k,n in counts):
        return None
    return (len(controls),tuple(sorted(counts)))


class Series:
    def __init__(self,path,notify):
        self.path=path
        self.notify=notify
        self.values={}
        self.sent={}
        self.history=[]
        self.context={}
        self.counts={}

    def observe(self,pid,started,log,target,module):
        def event(kind,**e):
            name=e.get("module")
            if kind=="window-content":
                self.counts[name]=e["counts"]
            elif kind=="warm-command":
                self.sent[name]=e["elapsed"]
            elif kind=="skip":
                self.values[name]=e["reason"]
            elif kind=="warm-ready":
                if name==module:
                    ms=round(1000*(route.started-started+e["elapsed"]),1)
                    self.values["Start "+module]=ms
                    log("window-replied",sinceLaunchMs=ms)
                else:
                    self.context[name]=tuple(self.history)
                    self.values[name]=round(1000*(e["elapsed"]-self.sent[name]),1)
                self.history.append(name)
        route=WarmWindows(pid,self.path,module,",".join(WINDOWS),clock=time.perf_counter,log=event)
        route.todo=[name for name in WINDOWS if name!=module]
        route.measure=True
        route.sample=sample
        route.quick=True
        desk=win.thread_desk(win.kernel.GetCurrentThreadId())
        def guard(h):
            return ui.foreground()==h and ui.pid_of(h)==pid and not editor_activity(pid)
        handle=win32api.OpenProcess(0x100000,False,pid)
        try:
            while win32event.WaitForSingleObject(handle,25)==win32event.WAIT_TIMEOUT:
                route.tick(desk,guard)
                if route.reason:
                    self.values["status"]=route.reason
                    self.notify(route.reason)
                    win32event.WaitForSingleObject(handle,win32event.INFINITE)
                    break
            self.values.setdefault("status","closed")
        finally:
            handle.Close()


def render(runs):
    lines=["SC2 Editor • Original / V14 • мс",
           "Start включает запуск и карту. Остальные строки — от команды меню до первого",
           "ответа с повторным подтверждением числа контролов и строк через 150 мс.",
           "Опрос каждые 25 мс плюс время проверок. Загрузка всех панелей не гарантирована.",
           "Сравниваются только полные пары с одинаковой последовательностью окон.",
           "Коэффициент больше 1 означает ускорение. Время указано по медиане.","",
           "Окно | Original | V14 | × | пар"]
    keys=["Start Text","Cutscenes"] if len(WINDOWS)==2 else ["Start Text","Start Triggers",*WINDOWS]
    for key in keys:
        pairs=[]
        for i in range(0,len(runs)-1,2):
            a,b=runs[i:i+2][::1 if i==0 else -1]
            x,y=a.values.get(key),b.values.get(key)
            if (isinstance(x,(int,float)) and isinstance(y,(int,float)) and min(x,y)>0
                    and a.context.get(key)==b.context.get(key)
                    and a.counts.get(key.removeprefix("Start "))==b.counts.get(key.removeprefix("Start "))):
                pairs.append((x,y))
        if pairs:
            a,b=map(median,zip(*pairs))
            lines.append(f"{key} | {a:.1f} | {b:.1f} | {a/b:.2f} | {len(pairs)}")
        else:
            lines.append(key+" | нет сопоставимой пары")
    for i,run in enumerate(runs):
        lines.extend(["",f"{i+1}. {ORDER[i]} • {FIRST[i]}"])
        lines.extend(f"{k} | {v}" for k,v in run.values.items())
        lines.extend(f"{k} • контролы и строки {v}" for k,v in run.counts.items())
    return "\n".join(lines)+"\n"


def main():
    global WINDOWS,FIRST
    import sys
    if "--cutscenes" in sys.argv:
        WINDOWS=("Text","Cutscenes")
        FIRST=("Text",)*4
    import tkinter as tk
    from tkinter import filedialog,messagebox
    root=tk.Tk()
    root.withdraw()
    for key in ("SC2_ACCEL_LAUNCH_LOG","SC2_V13_MARKS"):
        os.environ.pop(key,None)
    try:
        path=filedialog.askopenfilename(title="Копия карты для сравнения всех окон",
                                        filetypes=[("StarCraft II","*.SC2Map *.SC2Mod")])
        if not path:
            return
        folder=Path(__file__).parent/"V14 Reports"
        folder.mkdir(exist_ok=True)
        dest=folder/f"Windows-{time.time_ns()}.txt"
        def identity():
            return [(s.st_ino,s.st_size,s.st_mtime_ns) for s in
                    (Path(p).stat() for p in (args[0],args[4]))]
        runs=[]
        for i,(arm,first) in enumerate(zip(ORDER,FIRST)):
            args=command(path,first)
            if i==0:
                initial=identity()
            if not messagebox.askokcancel("Сравнение окон",f"{i+1}/4 · {arm} · старт с {first}\n"
                    "Закройте остальные редакторы. Разрешить последовательное открытие модулей?\n"
                    "Не трогайте мышь и клавиатуру до уведомления. Ввод прервёт серию. "
                    "Затем закройте редактор без сохранения."):
                break
            if identity()!=initial:
                raise RuntimeError("Изменился файл карты или редактора.")
            run=Series(path,lambda status:messagebox.showinfo("Окна SC2",f"Результат — {status}. "
                        "Закройте редактор без сохранения для продолжения."))
            trial(args,arm,run.observe)
            if identity()!=initial:
                raise RuntimeError("Файл изменился. Замер исключён.")
            runs.append(run)
            dest.write_text(render(runs),encoding="utf-8-sig")
        if runs:
            messagebox.showinfo("Сравнение",render(runs).split("\n\n1.")[0]+"\n\n"+str(dest))
    except Exception as exc:
        messagebox.showerror("Сравнение",str(exc))
    finally:
        root.destroy()


if __name__=="__main__":
    main()
