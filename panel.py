import argparse
import json
import os
import queue
import threading
import tkinter as tk
from concurrent.futures import ThreadPoolExecutor
from workload import budget
from document_index import NON_DATA
from pathlib import Path
from tkinter import filedialog, ttk
from PIL import Image, ImageTk
from core import Library
import native
from toolkit import WarmEditor
from direct_open import FLAGS, launch, warm_launched_windows


class Panel:
    def __init__(self, root):
        self.root = root
        root.title("SC2 Editor Accelerator")
        root.geometry("1080x680")
        self.editor_pid = None
        self.pool = ThreadPoolExecutor(max_workers=3, thread_name_prefix="accelerator")
        self.editor_pool = ThreadPoolExecutor(max_workers=1, thread_name_prefix='hidden-editor')
        from ui_delivery import inbox
        self.events = inbox(root,self._deliver)
        self.version = self.selection = 0
        self.lib = None
        self.pending = {}
        self.query = tk.StringVar()
        self.group = tk.StringVar(value="Все")
        self.status = tk.StringVar(value="Выберите сохранённую карту или папку компонентов.")
        self.backend = tk.StringVar(value="vulkan")
        bar = ttk.Frame(root, padding=8)
        bar.pack(fill="x")
        ttk.Button(bar, text="Открыть карту", command=self.open_file).pack(side="left")
        ttk.Button(bar, text="Папка компонентов", command=self.open_folder).pack(side="left")
        ttk.Button(bar, text="Каталоги игры", command=self.prepare_catalogs).pack(side="left")
        self.refresh = ttk.Button(bar, text="Обновить", command=lambda: self.load(self.lib.path) if self.lib else None)
        self.refresh.pack(side="left")
        ttk.Button(bar, text="Завершить фоновый редактор", command=self.stop_editor).pack(side="right")
        ttk.Label(bar, text="Рендер фонового редактора").pack(side="left", padx=(24,4))
        ttk.Combobox(bar, textvariable=self.backend, values=("vulkan","legacy"),
                     state="readonly", width=9).pack(side="left")
        ttk.Label(bar, text="Потоки DLL").pack(side="left", padx=(12,3))
        self.threads = tk.StringVar(value=str(native.WORKERS))
        threads = ttk.Combobox(bar, textvariable=self.threads, values=tuple(range(1,native.MAX_WORKERS+1)), state="readonly", width=2)
        threads.pack(side="left")
        threads.bind("<<ComboboxSelected>>", self.set_threads)
        tabs = ttk.Frame(root,padding=(8,0,8,6))
        tabs.pack(fill="x")
        ttk.Label(tabs,text="Модуль редактора").pack(side="left")
        self.module_name = tk.StringVar(value="Cutscenes")
        self.module_box = ttk.Combobox(tabs,textvariable=self.module_name,state="readonly",
                                       values=tuple(FLAGS),width=19)
        self.module_box.pack(side="left",padx=6)
        self.auto_module = tk.BooleanVar(value=False)
        self.stop_warm = threading.Event()
        ttk.Checkbutton(tabs,text="Готовить все окна при открытии карты",
                        variable=self.auto_module,command=self.stop_warmup).pack(side="left")
        ttk.Button(tabs,text="Обычный редактор",
                   command=self.launch_direct).pack(side="left")
        self.direct_stop = threading.Event()
        ttk.Button(tabs,text="Запустить и прогреть все окна",
                   command=lambda:self.launch_direct(True)).pack(side="left")
        ttk.Button(tabs,text="Остановить прогрев",command=self.stop_preparation).pack(side="left")
        background = ttk.Frame(root,padding=(8,0,8,6))
        background.pack(fill="x")
        ttk.Label(background,text="Фоновый редактор").pack(side="left",padx=(0,5))
        for label, action in (("Открыть модуль","module"),("Обновить список","modules"),
                              ("Прогреть Data и Cutscenes","prewarm"),("Прогреть все","prewarm_all"),("Импорт катсцены…","scene")):
            ttk.Button(background,text=label,command=lambda op=action:self.native(op)).pack(side="left")
        preview = ttk.Frame(root,padding=(8,0,8,6))
        preview.pack(fill="x")
        ttk.Label(preview,text="Камера катсцены").pack(side="left")
        self.camera = tk.StringVar()
        ttk.Entry(preview,textvariable=self.camera,width=28).pack(side="left",padx=5)
        ttk.Label(preview,text="Время, мс").pack(side="left")
        self.frame_time = tk.StringVar(value="0")
        ttk.Entry(preview,textvariable=self.frame_time,width=9).pack(side="left",padx=5)
        ttk.Button(preview,text="Показать кадр",command=lambda:self.native("frame")).pack(side="left")
        search = ttk.Frame(root, padding=(8,0,8,8))
        search.pack(fill="x")
        ttk.Label(search, text="Поиск").pack(side="left")
        text = ttk.Entry(search, textvariable=self.query)
        text.pack(side="left", fill="x", expand=True, padx=6)
        root.bind("<Control-f>", lambda _: text.focus_set())
        ttk.Combobox(search, textvariable=self.group, state="readonly",
                     values=("Все","Модели","Data","UI","Триггеры","Модели и иконки")).pack(side="left")
        pane = ttk.Panedwindow(root, orient="horizontal")
        pane.pack(fill="both", expand=True, padx=8)
        left = ttk.Frame(pane)
        pane.add(left, weight=3)
        self.table = ttk.Treeview(left, columns=("domain","id","title"), show="headings", selectmode="browse")
        for col, label, width in [("domain","Каталог",95),("id","ID",200),("title","Название",200)]:
            self.table.heading(col, text=label)
            self.table.column(col, width=width)
        scroll = ttk.Scrollbar(left, command=self.table.yview)
        scroll.pack(side="right",fill="y")
        self.table.configure(yscrollcommand=scroll.set)
        self.table.pack(fill="both",expand=True)
        self.table.bind("<<TreeviewSelect>>", lambda _: self.details())
        right = ttk.Frame(pane)
        pane.add(right, weight=2)
        self.picture = ttk.Label(right, anchor="center")
        self.picture.pack(fill="x")
        self.detail = tk.Text(right, wrap="word", height=12, width=38)
        self.detail.pack(fill="both", expand=True)
        actions = ttk.Frame(root, padding=8)
        actions.pack(fill="x")
        for label, fn in [
            ("Прогреть редактор", lambda: self.native("prepare")), ("Рельеф D3D11", self.relief), ("Terrain в редакторе", lambda: self.native("terrain")),
            ("Объект в Data", lambda: self.native("data")), ("Компиляция триггеров", lambda: self.native("triggers")),
            ("Упоминания ID", self.uses), ("Зависимости", self.dependencies)]:
            ttk.Button(actions, text=label, command=fn).pack(side="left")
        ttk.Label(root,textvariable=self.status,wraplength=1050,padding=(8,4)).pack(fill="x")
        self.after = None
        self.native_busy = False
        self.editor = WarmEditor(with_picker=True)
        for var in (self.query,self.group):
            var.trace_add("write", self.schedule_search)
        root.after(40,self.poll)
        root.protocol("WM_DELETE_WINDOW", self.close)

    def close(self):
        if getattr(self,"_closing",False):
            return
        self._closing=True
        self.stop_search()
        self.version += 1
        self.direct_stop.set()
        self.stop_warmup()
        self.pool.shutdown(wait=False, cancel_futures=True)
        self.editor_pool.submit(self.editor.close)
        self.editor_pool.shutdown(wait=False)
        if getattr(self.events,"close",None):
            self.events.close(self.root.destroy)
        else:
            self.root.destroy()

    def set_threads(self, _):
        native.WORKERS = int(self.threads.get())
        if self.lib:
            self.lib.search.cache_clear()
        self.schedule_search()

    def launch_direct(self, warm=False):
        path = self.lib.path if self.lib else filedialog.askopenfilename(filetypes=[("StarCraft II","*.SC2Map *.SC2Mod")])
        if path:
            try:
                module = self.module_name.get()
                self.direct_stop.set()
                process = launch(path,module)
                self.editor_pid = process.pid
                self.status.set(f"Редактору передана карта {Path(path).name}, стартовый модуль {module}.")
                if warm:
                    self.direct_stop = stop = threading.Event()
                    self.task("direct",lambda:warm_launched_windows(process,path,module,stop),
                              lambda names:self.status.set(f"Подготовлено окон обычного редактора: {len(names)}."))
            except (KeyError,OSError,ValueError) as error:
                self.status.set(str(error))

    def open_file(self):
        path = filedialog.askopenfilename(filetypes=[("StarCraft II","*.SC2Map *.SC2Mod"),("Все","*")])
        if path:
            self.load(path)

    def open_folder(self):
        path = filedialog.askdirectory()
        if path:
            self.load(path)

    def task(self, name, fn, callback, token=None):
        previous = self.pending.get(name)
        if previous:
            previous.cancel()
        future = (self.editor_pool if name in ('native','warm') else self.pool).submit(fn)
        self.pending[name] = future

        version = self.version
        future.add_done_callback(lambda f: self.events.put((name, version, token, f, callback)))

    def poll(self):
        if getattr(self,"_closing",False) is True:
            return
        if isinstance(getattr(self,"editor_pid",None), int):
            from workload import editor_activity
            if editor_activity(self.editor_pid):
                budget.interact()
        Panel._deliver(self)
        active=self.pending and not getattr(self.events,"enabled",False)
        self.root.after(12 if active else 80,self.poll)

    def _deliver(self):
        while not self.events.empty():
            name, version, token, future, cb = self.events.get()
            if self.pending.get(name) is not future:
                continue
            self.pending.pop(name, None)
            if name == "native":
                self.native_busy = False
            if (version != self.version or future.cancelled() or
                    (token is not None and token != self.selection)):
                continue
            try:
                cb(future.result())
            except Exception as exc:
                self.status.set(str(exc)[:900])

    def load(self, path):
        self.stop_search()
        self.version += 1
        self.stop_warmup()
        for name in ("preview", "load", "search"):
            future = self.pending.pop(name, None)
            if future:
                future.cancel()
        self.editor_pool.submit(self.editor.invalidate)
        self.lib = None
        self.table.delete(*self.table.get_children())
        self.clear()
        self.status.set(f"Индексация · {path}")
        version = self.version
        self.task("load", lambda: Library(path,cancelled=lambda: version!=self.version), self.loaded)
        document = Path(path)
        if self.auto_module.get() and document.is_file() and document.suffix.lower() in (".sc2map",".sc2mod"):
            backend, module = self.backend.get(), self.module_name.get()
            self.stop_warm = threading.Event()
            stop = self.stop_warm
            self.task("warm", lambda: self.editor.warm_windows(document,backend,module,stop),
                      lambda opened: self.status.set(f"Готово окон: {len(opened)}. Выбран {module}."))

    def stop_warmup(self):
        self.stop_warm.set()
        pending = self.pending.pop("warm",None)
        if pending:
            pending.cancel()

    def stop_preparation(self):
        self.stop_warmup()
        self.direct_stop.set()
        self.status.set("Прогрев остановится после текущего окна.")

    def loaded(self, lib):
        self.lib = lib
        self.root.title(f"{lib.path.name} — SC2 Editor Accelerator")
        self.search()

    def stop_search(self):
        if getattr(self,"_query_marker",None) is not None:
            self._query_marker=None
            previous=self.pending.pop("search",None)
            if previous is not None:
                previous.cancel()

    def schedule_search(self, *_):
        self.stop_search()
        budget.interact(.075)
        if self.after:
            self.root.after_cancel(self.after)
        self.after = self.root.after_idle(self.search)

    def search(self):
        self.after = None
        self.stop_search()
        if self.lib:
            lib, q, group = self.lib, self.query.get(), self.group.get()
            if (len(lib.rows)>65536 and os.getenv("SC2_ACCEL_PANEL_CANCEL","1")=="1"
                    and hasattr(lib,"interactive_search")):
                self._query_marker=mark=object()
                def cancelled():
                    return self._query_marker is not mark
                def find():
                    if cancelled():
                        raise InterruptedError("Superseded search")
                    return lib.interactive_search(q,group,cancelled=cancelled)
            else:
                def find():
                    return lib.search(q,group)
            self.task("search", find,
                      lambda rows: self.results(rows) if (q,group)==(self.query.get(),self.group.get()) else None)

    def results(self, rows):
        ordered = tuple(map(str,rows))
        previous_order = self.table.get_children()
        existing = set(previous_order)
        removed = existing.difference(ordered)
        if removed:
            self.table.delete(*removed)
        if not self.table.selection():
            self.clear()
        from tk_rows import apply
        additions=[]
        for i, key in zip(rows,ordered):
            if key not in existing:
                additions.extend((key,self.lib.rows[i][:3]))
        apply(self.table,(),additions)
        if ordered != previous_order:
            self.table.set_children("", *ordered)
        self.status.set(f"По сохранению · записей {len(self.lib.rows)} · показано {len(rows)} из первых 400 совпадений"
                        f" · замечаний к источникам {len(self.lib.warnings)}")

    def clear(self):
        preview=self.pending.pop("preview",None)
        if preview:
            preview.cancel()
        self.selection += 1
        self.picture.configure(image="")
        self.picture.image = None
        self.show_text("")

    def show_text(self, text):
        self.detail.configure(state="normal")
        self.detail.delete("1.0","end")
        self.detail.insert("end",text)
        self.detail.configure(state="disabled")

    def selected(self):
        items = self.table.selection()
        return self.lib.rows[int(items[0])] if self.lib and items else None

    def details(self):
        self.clear()
        row = self.selected()
        if row:
            fields = ", ".join(self.lib.properties.get(row[:2],()))
            self.show_text("\n".join([row[1],row[2],row[3],row[4],row[7],row[5],fields,row[6]]))
            if row[5]:
                lib = self.lib
                self.task("preview",lambda: lib.preview(row[5]),self.show_image,self.selection)

    def show_image(self, image):
        if not isinstance(image,Image.Image):
            with Image.open(image) as source:
                image = source.copy()
        image.thumbnail((380,320))
        self.picture.image = ImageTk.PhotoImage(image)
        self.picture.configure(image=self.picture.image)

    def uses(self):
        row = self.selected()
        if row:
            hits = self.lib.usages(row)
            self.results(hits[:400])
            self.status.set(f"Ссылки на {row[0]}/{row[1]} в сохранённых данных: {len(hits)}")

    def prepare_catalogs(self):
        if self.lib:
            from casc import prepare
            path = self.lib.path
            self.status.set("Чтение локально установленных каталогов CASC…")
            self.task("casc",lambda:prepare(path),lambda _:self.load(path))

    def dependencies(self):
        if self.lib:
            self.clear()
            self.show_text("\n".join(map(str,self.lib.layers))+"\n\n"+"\n".join(self.lib.warnings))

    def relief(self):
        if self.lib:
            self.clear()
            self.task("preview", self.lib.relief, self.show_image, self.selection)

    def stop_editor(self):
        self.stop_warmup()
        if self.native_busy and self.editor.current_job:
            self.task("cancel",self.editor.cancel,lambda _:self.status.set("Запрошена остановка фоновой операции."))
        elif not self.native_busy:
            self.native_busy = True
            self.task("native",self.editor.close,lambda _:self.status.set("Фоновый редактор завершён."))

    def native(self, operation):
        if self.native_busy or not self.lib:
            return
        path, backend, row = self.lib.path, self.backend.get(), self.selected()
        if not path.is_file():
            self.status.set("Toolkit принимает сохранённый архив SC2Map или SC2Mod.")
            return
        if operation=="data" and (not row or row[0] in NON_DATA):
            self.status.set("Выберите объект каталога Data.")
            return
        camera, time_ms = self.camera.get(), self.frame_time.get()
        module = self.module_name.get()
        scene = None
        if operation=="scene":
            scene = filedialog.askopenfilename(filetypes=[("StarCraft II Cutscene","*.SC2Cutscene")])
            if not scene:
                return
        self.stop_warmup()
        self.native_busy = True
        self.status.set("Работает редактор на изолированном рабочем столе…")
        def perform():
            return self.editor.execute(path, backend, operation, row, module=module, scene=scene, camera=camera,time_ms=time_ms)
        def done(result):
            self.clear()
            if operation == "modules":
                self.module_box.configure(values=result["modules"])
                self.status.set("Список обновлён из меню Modules фонового редактора.")
                return
            if operation=="triggers":
                # Keep the generated script out of the Tk text widget. Big maps
                # can produce megabytes of output on each explicit compile.
                shown={k:v for k,v in result.items() if k not in ("galaxy","operationDiagnostics","steps")}
                self.show_text(json.dumps(shown,ensure_ascii=False,indent=2))
                self.status.set("Штатная компиляция подтверждена." if result.get("verifiedCompilation")
                                else "Компиляция не подтверждена. Проверьте диагностику.")
                return
            if isinstance(result,Path):
                self.show_image(result)
            else:
                self.show_text(json.dumps(result,ensure_ascii=False,indent=2))
            self.status.set("Объект Data из проверенного снимка этого сеанса." if isinstance(result,dict)
                            and result.get("acceleratorCacheHit") else "Фоновая операция завершена.")
        self.task("native",perform,done)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("map",nargs="?")
    args = parser.parse_args()
    root = tk.Tk()
    panel = Panel(root)
    if args.map:
        panel.load(args.map)
    root.mainloop()
