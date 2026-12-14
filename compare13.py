"""One document, one initial module, explicit consent before every process."""
import os
from pathlib import Path
from statistics import median
from load16 import Background, LIMIT
import subprocess
import time

from catalog_launch import start_editor
from direct_open import command,FLAGS
from opening_io import prepare
from session13 import monitor,warm_install

ORDER=("Original","V16","V16","Original")


def trial(args,arm,observer=None,background=None):
    target=Path(args[4]).name.casefold()
    module=next(k for k,v in FLAGS.items() if args[5]=='-'+v)
    seen=[]
    registered=False
    def log(event,**fields):
        nonlocal registered
        if event=="hook-registered":
            registered=True
        if event=="window-replied" and not seen:
            seen.append(fields["sinceLaunchMs"])
            if background:
                background.checkpoint()
    observe=observer or monitor
    if background:
        background.before()
    started=time.perf_counter()
    if arm=="Original":
        with subprocess.Popen(args,cwd=Path(args[0]).parent) as child:
            if background:background.attach(child.pid)
            observe(child.pid,started,log,target,module)
    else:
        install=warm_install(log)
        doc=prepare(Path(args[4]),log)
        try:
            with start_editor(args, on_hook=log) as pid:
                if background:background.attach(pid)
                observe(pid,started,log,target,module)
        finally:
            doc.set()
            install.set()
        if not registered:
            raise RuntimeError("V16 не подключилась. Сравнение остановлено.")
    if not seen:
        raise RuntimeError("Нет подтверждения выбранной карты и модуля. Время не учтено.")
    return seen[0]


def report(module,values,loads=None):
    lines=[module+" — запуск с картой до первого ответа окна, мс",
           "Включена подготовка перед созданием процесса. Запуск Python и выбор файла исключены.",
           "Первый ответ окна не гарантирует готовность всех панелей. Опрос каждые 90–300 мс.",
           "Это время загрузки вместе с запуском, а не задержка после клика по вкладке.",""]
    lines.extend(f"{i}. {arm}  {v}" for i,(arm,v) in enumerate(zip(ORDER,values),1))
    if loads is not None:
        lines.append(f"Исключаются пары с фоном выше {LIMIT:g}% CPU или без счётчиков.")
        lines.extend(f"{i}. {item.summary()}" for i,item in enumerate(loads,1))
    pairs=[]
    for i in range(0,len(values)-1,2):
        if loads is not None and not (loads[i].valid and loads[i+1].valid):
            continue
        pairs.append(values[i:i+2][::1 if i==0 else -1])
    if not pairs and len(values)>=2:
        lines.append("Нет сопоставимых пар.")
    if pairs:
        a,b=map(median,zip(*pairs))
        lines.append(f"По полным парам ({len(pairs)}) медианы Original {a:g} мс и V16 {b:g} мс.")
        if a and b:
            lines.append(f"Original / V16 = {a/b:.2f}×. Изменение времени {(b/a-1)*100:+.1f}%.")
    lines.append("Порядок и файловый кэш влияют на результат. Для проверки повторите серию.")
    return "\n".join(lines)+"\n"


def compare(root,module):
    from tkinter import filedialog,messagebox
    path=filedialog.askopenfilename(parent=root,title="Выберите копию карты",
                                     filetypes=[("StarCraft II","*.SC2Map *.SC2Mod")])
    if not path:
        return
    args=command(path,module)
    def identity():
        return [(s.st_size,s.st_mtime_ns,s.st_ino) for s in (Path(p).stat() for p in (args[0],args[4]))]
    initial=identity()
    folder=Path(__file__).parent/"V16 Reports"
    folder.mkdir(exist_ok=True)
    file=folder/f"Compare-{time.time_ns()}-{module}.txt"
    values=[]
    loads=[]
    for arm in ORDER:
        if not messagebox.askokcancel("SC2 Editor",f"Запуск {len(values)+1}/4 — {arm} · {module}\n"
            "Закройте остальные редакторы. Оставьте окно активным до загрузки. "
            "Затем закройте редактор без сохранения. Отмена завершит серию.",parent=root):
            break
        if identity()!=initial:
            raise RuntimeError("Файл изменился. Начните серию заново.")
        loads.append(Background())
        value=trial(args,arm,background=loads[-1])
        if identity()!=initial:
            raise RuntimeError("Файл изменился. Замер исключён.")
        values.append(value)
        file.write_text(report(module,values,loads),encoding="utf-8-sig")
    if values:
        messagebox.showinfo("SC2 Editor",report(module,values,loads)+"\n"+str(file),parent=root)


def main():
    import tkinter as tk
    from tkinter import ttk,messagebox
    for key in ("SC2_ACCEL_LAUNCH_LOG","SC2_V13_MARKS"):
        os.environ.pop(key,None)
    os.environ["SC2_V13_REPORT"]="1"
    root=tk.Tk()
    root.title("SC2 Editor · Original / V16")
    ttk.Label(root,text="Первый модуль при открытии карты").pack(padx=28,pady=12)
    menu=ttk.Combobox(root,values=list(FLAGS),state="readonly")
    menu.set("Triggers")
    menu.pack()
    def run():
        root.withdraw()
        try:
            compare(root,menu.get())
        except Exception as exc:
            messagebox.showerror("SC2 Editor",str(exc))
        finally:
            root.destroy()
    ttk.Button(root,text="Выбрать карту…",command=run).pack(pady=18)
    root.mainloop()


if __name__=="__main__":
    main()
