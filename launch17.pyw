"""Interactive launcher. The invisible child owns the catalog registration until Editor exit."""
import os
import subprocess
import sys
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
from pathlib import Path
candidate="--candidate" in sys.argv
if candidate:
    os.environ.setdefault("SC2_V17_HOME",r"L:\SC2_Acceleration\P279\stable")
from acceleration17 import HOME, DLL, FEATURES, prune, settings
from direct_open import FLAGS

def main():
    window=tk.Tk()
    window.title("SC2 Editor Acceleration  ·  V17")
    window.resizable(False,False)
    box=ttk.Frame(window,padding=16 if candidate else 24)
    box.pack(fill="both",expand=True)
    ttk.Label(box,text="SC2 Editor Acceleration",font=("Segoe UI",18,"bold")).grid(row=0,column=0,columnspan=3,sticky="w")
    ttk.Label(box,text="V17   /   5.0.17.98745   /   Исследовательская сборка",foreground="#58657b").grid(row=1,column=0,columnspan=3,sticky="w",pady=(0,22))
    document=tk.StringVar()
    def browse():
        p=filedialog.askopenfilename(filetypes=[("StarCraft II","*.SC2Map *.SC2Mod")])
        if p:document.set(p)
    ttk.Label(box,text="Карта (необяз.)").grid(row=2,column=0,sticky="w")
    ttk.Entry(box,textvariable=document,width=42).grid(row=2,column=1,padx=12)
    ttk.Button(box,text="Выбрать…",command=browse).grid(row=2,column=2)
    mode=tk.StringVar(value="Auto")
    module=tk.StringVar(value="Text")
    workers=tk.StringVar(value="2")
    for row,text,var,vals in [(3,"Первое окно",module,tuple(FLAGS)),(4,"Режим",mode,("Auto","Original","Experimental")),(5,"Работники",workers,("1","2","4","8"))]:
        ttk.Label(box,text=text).grid(row=row,column=0,sticky="w",pady=6)
        widget=ttk.Combobox(box,textvariable=var,values=vals,state="readonly")
        widget.grid(row=row,column=1,sticky="w",padx=12)
    options=ttk.LabelFrame(box,text="Эксперименты",padding=10)
    options.grid(row=6,columnspan=3,sticky="ew",pady=12)
    selected={}
    captions=("Фоновые пути ресурсов","Таблица Data","Деревья Triggers и UI","Быстрый переход Data","Каталог Cutscenes","Приоритет команд","Console → browse")
    if candidate:
        window.title("SC2 Editor Acceleration  ·  V17 Preview  ·  CPU")
        captions+=("UI · сверка индекса","Triggers · сверка индекса","UI · отложенные ветви",
                   "Triggers · отложенные ветви","Data Jump · индекс","Data Jump · потоки",
                   "Data · подписи ячеек","Data · размеры строк","Карта · чтение при запуске","Cutscenes · повтор каталога")
        assert len(captions)==len(FEATURES)
    for i,(name,caption) in enumerate(zip(FEATURES,captions)):
        selected[name]=tk.BooleanVar(value=name==("layout-tree" if candidate else "archive"))
        ttk.Checkbutton(options,text=caption,variable=selected[name]).grid(row=i//2,column=i%2,sticky="w",padx=8,pady=4)
    watch=tk.BooleanVar(value=False)
    warm=tk.BooleanVar(value=False)
    ttk.Checkbutton(options,text="Локальный прогрев файлов",variable=warm).grid(row=len(captions)//2,column=1,sticky="w",padx=8)
    ttk.Checkbutton(box,text="Записать время отклика окон на этом рабочем столе",variable=watch).grid(row=7,columnspan=2,sticky="w",pady=6)
    info=tk.StringVar()
    def update(*_):
        active=mode.get()=="Experimental"
        for control in options.winfo_children():
            control.configure(state="normal" if active else "disabled")
        widget.configure(state="readonly" if active else "disabled")
        info.set({"Auto":"Пока ни одна функция не прошла итоговую проверку. Запустится штатный редактор.",
                  "Original":"Штатный запуск без расширения.",
                  "Experimental":"Используйте копию карты. Сверка индекса служит для диагностики. При несовместимости запустится штатный редактор." if candidate else "Используйте копию карты. Пути ресурсов могут сохраняться на диске. При несовместимости запустится штатный редактор."}[mode.get()])
    mode.trace_add("write",update)
    update()
    ttk.Label(box,textvariable=info,wraplength=460).grid(row=8,columnspan=3,sticky="w")
    def start():
        p=Path(document.get())
        if document.get() and (not p.is_file() or p.suffix.lower() not in (".sc2map",".sc2mod")):
            return messagebox.showerror("Документ","Выберите файл SC2Map или SC2Mod.")
        args=[sys.executable,"-B","-X","utf8",Path(__file__).with_name("acceleration17.py"),
              "--module",module.get(),"--mode",mode.get()]
        if document.get():args.append(p.resolve())
        if watch.get():args.append("--monitor")
        if mode.get()=="Experimental":
            if warm.get():args.append("--preload")
            features=[k for k,v in selected.items() if v.get()]
            if not features or not DLL.is_file():
                return messagebox.showerror("V17","Нужны собранная DLL и хотя бы один выбранный эксперимент.")
            try:settings(features,int(workers.get()))
            except ValueError as exc:return messagebox.showerror("V17",str(exc))
            args+=["--workers",workers.get(),"--enable",*features]
        subprocess.Popen(args,creationflags=subprocess.CREATE_NO_WINDOW)
        window.destroy()
    def clean():
        try:
            prune(HOME/"assets-v17",0)
            messagebox.showinfo("V17","Кэш V17 очищен.")
        except OSError as e:messagebox.showerror("V17",str(e))
    def personal():
        from primary17 import render
        try:os.startfile(render(HOME))
        except OSError as e:messagebox.showerror("V17",str(e))
    ttk.Button(box,text="Мои замеры",command=personal).grid(row=7,column=2,sticky="ew")
    def report():
        path=HOME/"report/index.html"
        if path.is_file():os.startfile(path)
        else:messagebox.showinfo("V17","Отчёт ещё не создан.")
    for i,(name,fn) in enumerate([("Очистить кэш",clean),("Отчёт",report),("Запустить",start)]):
        ttk.Button(box,text=name,command=fn).grid(row=9,column=i,pady=(20,0),sticky="ew",padx=3)
    window.mainloop()

if __name__=="__main__":
    main()
