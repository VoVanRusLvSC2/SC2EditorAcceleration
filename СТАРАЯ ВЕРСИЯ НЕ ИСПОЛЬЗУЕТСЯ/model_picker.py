"""Document-scoped model chooser owned by the launched Galaxy Editor window."""

import argparse
import os
import ctypes as c
import json
import queue
import re
import threading
import time
import tkinter as tk
from concurrent.futures import ThreadPoolExecutor
from ctypes import wintypes as w
from pathlib import Path
from tkinter import ttk

import native
from workload import budget, editor_activity
from cutscene_layout import CutsceneLayout
from catalog_launch import record
import picker_windows as ui
from model_catalog import batches, current_sources, source_stamp
from modules import active_frame, frames, kernel, thread_desk


def searchable(row):
    return " ".join(row).casefold().replace("\\", "/")


def init_accessibility():
    import pythoncom

    pythoncom.CoInitialize()


class Picker:
    def __init__(
        self,
        root,
        pid,
        document,
        caption_name,
        private=False,
        session=None,
        instance=None,
        warm=None,
        priority=None,
    ):
        self.priority=priority if not private else None
        self.root, self.pid, self.document = root, pid, document
        self.filename = caption_name
        self.layout = None if private else CutsceneLayout(pid)
        self.private = private
        self.session, self.instance = session, instance
        self.seed = caption_name
        self.next_state_check = 0
        self.anchor = self.context = None
        self.window = None
        from ui_delivery import inbox
        self.events = inbox(root,self._deliver)
        self.blocks = []
        self.scene_rows = []
        self.version = self.generation = 0
        self.map_library = None
        self.map_key = None
        self.prepared_for = None
        self.search_job = None
        self.module_ready = threading.Event()
        self.indexer = ThreadPoolExecutor(1)
        self.index_job = None
        self.watched = {}
        self.next_source_check = 0.0
        self.next_scene_check = 0.0
        self.last_diagnostic = time.monotonic()
        self.wakeups = self.locates = 0
        self.last_input = None
        self.diagnostic = bool(os.getenv("SC2_ACCEL_LAUNCH_LOG"))
        self.asset_query = ""
        self.asset_query_since = 0.0
        self.index_stop = threading.Event()
        self.warm = None
        if warm and not private:
            from warm_windows import WarmWindows
            self.warm=WarmWindows(pid,document,warm,os.getenv("SC2_ACCEL_WARM_MODULES"),
                                  log=self.priority.log if self.priority else record)
        self.plan = os.getenv("SC2_ACCEL_INDEX","early" if self.warm else "auto")
        self.deferred_until = 0.0
        self.module_paths = {}
        self.finder = ThreadPoolExecutor(1)
        self.scenes = ThreadPoolExecutor(1, initializer=init_accessibility)
        self.desk = thread_desk(kernel.GetCurrentThreadId())
        self.status = "Индекс строится…"
        root.withdraw()
        root.overrideredirect(True)
        self.button=ttk.Button(root, text="Поиск…", command=self.open)
        self.button.pack(fill="both",expand=True)
        if self.warm:
            self.button.configure(text="Стоп",command=self.stop_warm)
        root.update_idletasks()
        self.tool = ui.ancestor(root.winfo_id(), 2)
        ui.set_long(self.tool, -20, ui.get_long(self.tool, -20) | 0x08000000 | 0x80)
        self.installed = tk.BooleanVar(value=False)
        self.signature = None
        self.targets = {}
        self.timer = root.after(100, self.poll)
        self.source_job = None
        self.closed = False

    def valid_doc(self, hwnd):
        if self.session and time.monotonic() >= self.next_state_check:
            self.next_state_check = time.monotonic() + 0.5
            try:
                state = json.loads(
                    (self.session / "worker.json").read_text("utf-8-sig")
                )
                name = state["currentDocument"]
                if self.pid != state["pid"] or self.instance != state["instanceId"]:
                    self.filename = ""
                elif name == self.seed:
                    self.filename = self.seed
                elif self.filename != name:
                    self.filename = ""
                    match = re.fullmatch(
                        r"NativeOpen-([a-f0-9]{12})[.]SC2(?:Map|Mod)", name, re.I
                    )
                    if match:
                        for path in (self.session / "opens").glob(
                            match[1] + "*/open-result.json"
                        ):
                            result = json.loads(path.read_text("utf-8-sig"))
                            if (
                                result.get("sourceUnchanged")
                                and result.get("status")
                                == "HIDDEN_NATIVE_DOCUMENT_OPENED"
                                and Path(result["source"]).resolve() == self.document
                                and Path(result["openedCopy"]).name == name
                            ):
                                self.filename = name
                                break
            except (OSError, ValueError, KeyError):
                self.filename = ""
        return bool(self.filename) and ui.linked_to(hwnd, self.pid, self.filename)

    def locate(self):
        self.locates += 1
        if not self.private and ui.pid_of(ui.foreground()) != self.pid:
            if self.layout and self.layout.tree:
                self.layout.restore()
            return None
        windows = frames(self.desk, self.pid, False)
        if self.layout:
            if self.layout.tree:
                title = next((title for h,title in windows if h==self.layout.frame), None)
                if (
                    title is None or ui.map_caption(title)
                    or ui.pid_of(self.layout.tree) != self.pid
                    or ui.ancestor(self.layout.tree, 2) != self.layout.frame
                    or time.monotonic() - self.layout.started > 60
                    or ui.pid_of(self.layout.frame) != self.pid
                ):
                    self.layout.restore()
            elif not any(
                ui.map_caption(title)
                and ui.map_caption(title) != self.filename.casefold()
                for _, title in windows
            ):
                initializing = [
                    (h, title)
                    for h, title in windows
                    if title.startswith("Cutscenes - [") and not ui.map_caption(title)
                ]
                self.layout.observe(initializing)
        if self.private:
            windows.sort(
                key=lambda pair: (
                    bool(ui.map_caption(pair[1])),
                    not bool(active_frame(pair[0])),
                )
            )
        for hwnd, title in windows:
            if not self.private and not active_frame(hwnd):
                continue
            document_matches = self.valid_doc(hwnd)
            if (self.priority and not self.warm and title.endswith(" - StarCraft II Editor")
                    and (title.count(" - ")==1 or document_matches)):
                self.priority.observe(title)
            if not document_matches:
                continue
            field = (
                ui.field_context(self.pid, hwnd) if not ui.map_caption(title) else None
            )
            if field:
                return hwnd, field
            if ui.archive_context(self.pid, hwnd):
                return hwnd, None
            if ui.map_caption(title):
                return hwnd, None
        return None

    def stop_warm(self,reason="cancelled"):
        if self.warm:
            self.warm.stop(reason)
            self.warm=None
            self.button.configure(text="Поиск…",command=self.open)

    def advance_warm(self,interacting):
        route=self.warm
        if not route:
            return
        if (self.window or interacting or (route.completed and ui.pid_of(ui.foreground())!=self.pid)):
            self.stop_warm("interrupted")
            return
        def guard(frame):
            return (ui.foreground()==frame and self.valid_doc(frame)
                    and not editor_activity(self.pid))
        try:
            route.tick(self.desk,guard)
        except (OSError,ValueError):
            self.stop_warm("unavailable")
            return
        if route.reason:
            self.stop_warm(route.reason)
        elif route.completed:
            index=len(route.completed)
            self.button.configure(text=f"Стоп {index}/{index+len(route.todo)}")

    def poll(self):
        if self.closed:
            return
        if self.diagnostic:
            self.wakeups += 1
            now = time.monotonic()
            if now-self.last_diagnostic >= 10:
                record("poll", elapsed=now-self.last_diagnostic, wakeups=self.wakeups,
                       locate=self.locates, searchOpen=self.window is not None, blocks=len(self.blocks))
                self.wakeups = self.locates = 0
                self.last_diagnostic = now
        if kernel.WaitForSingleObject(self.process, 0) != 258:
            self.close()
            return
        # Poll more closely only during a pending query or active preparation.
        active = (self.window and self.search_job and not self.search_job.done()
                  and not getattr(self.events,"enabled",False))
        self.timer = self.root.after(25 if active else 75 if self.warm else 150, self.poll)
        interacting = not self.private and editor_activity(self.pid)
        if interacting:
            budget.interact()
        if self.warm:
            self.advance_warm(interacting)
        if not self.window:
            try:
                self.refresh_anchor()
            except OSError:
                self.root.withdraw()
                self.anchor = None
        if self.window:
            now = time.monotonic()
            if now >= self.next_scene_check:
                self.next_scene_check = now + .15
                self.refresh_scene()
            if now >= self.next_source_check:
                self.next_source_check = now + 2
                self.check_sources()
        self._deliver()

    def _deliver(self):
        if getattr(self,"closed",False):
            return
        dirty = False
        while not self.events.empty():
            kind, version, payload = self.events.get()
            if kind in ("block", "indexed", "index_error","sources") and version != self.version:
                continue
            if kind == "outdated":
                if self.window and version == self.version:
                    self.signature = None
                    try:
                        self.index()
                    except OSError:
                        self.index_stop.set()
                        self.generation += 1
                        self.version += 1
                        self.results = []
                        self.blocks = []
                        self.table.delete(*self.table.get_children())
                        self.feedback.set("Источник временно недоступен")
            elif kind == "sources":
                # Both the model catalog and the saved document may resolve
                # dependencies. Keep the oldest stamp until the next generation.
                for path, stamp in payload.items():
                    self.watched.setdefault(path,stamp)
            elif kind == "block":
                self.blocks.append(payload)
                dirty = True
            elif kind in ("indexed", "index_error"):
                self.status = payload
                dirty = True
            elif (
                kind == "scene_error"
                and self.window
                and version == (self.open_id, self.scene_title, self.scene_version)
            ):
                self.feedback.set(payload)
            elif (
                kind == "scene"
                and self.window
                and version == (self.open_id, self.scene_title, self.scene_version)
            ):
                self.scene_rows, self.targets = payload
                dirty = True
            elif kind == "module_paths" and self.window and version == self.generation:
                self.module_paths=payload
            elif kind == "search_error" and self.window and version == self.generation:
                self.feedback.set(payload)
            elif kind == "results" and self.window and version == self.generation:
                prior = self.table.selection()
                selected = (
                    self.results[int(prior[0])] if prior and self.results else None
                )
                detached=getattr(self,"_detached",[])
                previous = detached or self.results
                scope=self.scope.get()
                same_scope=getattr(self,"_rendered_scope",None)==scope
                changed = bool(detached) or not same_scope or payload != previous
                self._rendered_scope=scope
                self._detached=[]
                self.results = payload
                if changed:
                    if prior:
                        self.table.selection_remove(*prior)
                    if len(previous)>len(payload):
                        self.table.delete(*(str(i) for i in range(len(payload),len(previous))))
                    if detached and payload:
                        self.table.set_children("",*(str(i) for i in range(min(len(previous),len(payload)))))
                    from tk_rows import apply
                    additions,changes=[],[]
                    for i, row in enumerate(payload):
                        if same_scope and i<len(previous) and row==previous[i]:
                            continue
                        name = row[1] or row[4]
                        if scope != "Модели" and row[4] and row[4] != name:
                            name = f"{row[4]} ({name})"
                        values = (row[0], name, row[2], row[3])
                        target=changes if i<len(previous) else additions
                        target.extend((str(i),values))
                    apply(self.table,changes,additions)
                    if selected is not None and selected in payload:
                        self.table.selection_set(str(payload.index(selected)))
                summary = (
                    self.status if self.scope.get() == "Модели" else self.scope.get()+" · по сохранению"
                )
                self.feedback.set(f"{summary} Показано: {len(payload)}")
                if self.diagnostic and payload and self.last_input is not None:
                    record("rows-applied", version=version, count=len(payload),
                           elapsed=time.perf_counter()-self.last_input)
                    self.last_input = None
            elif kind == "model_branches" and self.window and version == self.open_id:
                self.busy = False
                row, title, branches = payload
                menu = getattr(self, "branch_menu", None)
                if menu is not None and menu.winfo_exists():
                    menu.destroy()
                menu = self.branch_menu = tk.Menu(self.window, tearoff=False)
                for branch in branches:
                    menu.add_command(label=" / ".join(branch),
                                     command=lambda path=branch: self.add_model(path, row, title))
                self.feedback.set("Выберите ветвь каталога Cutscenes.")
                try:
                    menu.tk_popup(self.table.winfo_rootx(), self.table.winfo_rooty())
                finally:
                    menu.grab_release()
            elif kind == "applied" and self.window and version == self.open_id:
                self.busy = False
                if payload:
                    self.feedback.set(payload)
                else:
                    self.dismiss()
        if dirty and self.window and self.scope.get() == "Модели":
            self.search(preserve=True)

    def refresh_anchor(self):
        context = self.locate()
        if context:
            hwnd, field = context
            observation=getattr(self,"observations",None)
            if observation and not field and not self.warm:
                from modules import responsive_document
                observation.visit(hwnd,ui.caption(hwnd),time.perf_counter(),responsive_document)
            expected=self.priority.expected if self.priority else None
            if expected and not self.warm and not field:
                from modules import responsive_document
                title=ui.caption(hwnd)
                if title.startswith(expected+" - [") and responsive_document(hwnd,title):
                    self.priority.observe(title,ready=True)
            if not self.module_ready.is_set():
                record("anchor-ready", pid=self.pid)
                self.module_ready.set()
                self.deferred_until=time.monotonic()+1
            if self.signature is None and self.plan not in ("off","on-demand"):
                if self.plan=="idle" and time.monotonic()<self.deferred_until:
                    if not self.private and editor_activity(self.pid):
                        self.deferred_until=time.monotonic()+1
                else:
                    self.index()
            self.context = context
            if (self.signature and self.plan!="off" and not field
                    and ui.caption(hwnd).split(" - [",1)[0] in ("UI","Data","Triggers")
                    and self.prepared_for!=self.version):
                self.prepared_for=self.version
                # One queue owns creation and reuse. Interactive searches can
                # consume the same completed index instead of starting another.
                self.finder.submit(self.prepare_saved,(self.signature,self.version))
            x, y, width, height = ui.bounds(field[1] if field else hwnd)
            if field:
                button_box = (x, y, width, height)
            else:
                button_box = (x + max(0, width - 244), y + 34, 90, 25)
            if not self.anchor or self.anchor[0]!=hwnd:
                ui.set_long(self.tool, -8, hwnd)
            x, y, width, height = button_box
            if self.anchor != (*context, *button_box):
                if self.diagnostic:
                    record("anchor-update", pid=self.pid, field=bool(field))
                # Map without activation, including when the game is on another desktop.
                self.root.geometry(f"{width}x{height}+{max(0, x)}+{max(0, y)}")
                self.root.deiconify()
                ui.position(self.tool, 0, x, y, width, height, 0x10 | 0x40)
                self.anchor = (*context, *button_box)
        else:
            if self.anchor is not None:
                self.root.withdraw()
            self.anchor = None

    def request_document(self,key):
        if getattr(self,"_requested",None)!=key:
            with budget.condition:
                self._requested=key
                budget.condition.notify_all()

    def prepare_saved(self,key):
        if self.map_library is not None and self.map_key==key:
            return self.map_library
        from core import Library
        def cancelled():
            return self.closed or key[1]!=self.version
        try:
            maximum=min(16,max(0,int(os.getenv("SC2_ACCEL_DEMAND","8"))))
        except ValueError:
            maximum=8
        def demand():
            return maximum if getattr(self,"_requested",None)==key else 0
        budget.checkpoint(cancelled,demand=demand)
        watched={}
        def watch(path):
            if path!=self.document and path not in watched:
                watched[path]=source_stamp(path)
        loaded=Library(self.document,cancelled=cancelled,watch=watch,demand=demand)
        if cancelled():
            raise InterruptedError("Document changed")
        self.events.put(("sources",key[1],watched))
        self.map_library=loaded
        self.map_key=key
        return loaded

    def check_sources(self):
        # A component directory can require walking thousands of files.
        # Keep at most one background validation queued. Apply still rechecks.
        if self.source_job is not None and not self.source_job.done():
            return
        version, signature = self.version, self.signature
        watched = self.watched.copy()
        document = self.document

        def check():
            try:
                valid = (signature is not None and source_stamp(document) == signature[1]
                         and current_sources({p:v for p,v in watched.items() if p != document}))
            except OSError:
                valid = False
            if not valid:
                self.events.put(("outdated", version, None))

        self.source_job = self.indexer.submit(check)

    def source_signature(self):
        stamp = source_stamp(self.document)
        if stamp is None:
            raise FileNotFoundError("Карта недоступна")
        return str(self.document), stamp, self.installed.get()

    def index(self):
        if self.plan=="off":
            self.status="Индекс отключён для замеров"
            return
        signature = self.source_signature()
        installed = signature[2]
        if self.signature == signature and current_sources(self.watched):
            return
        self.signature = signature
        self.watched = {}
        self.index_stop.set()
        if self.index_job:
            self.index_job.cancel()
        stop = self.index_stop = threading.Event()
        self.version += 1
        version = self.version
        self.blocks = []
        self.module_paths = {}
        self.status = "Индекс строится…"
        if self.window:
            self.search()

        def work():
            count = 0
            try:
                record("index-start", version=version)
                def priority():
                    def publish(rows):
                        if not stop.is_set():
                            block = rows, native.SearchIndex([searchable(row) for row in rows])
                            self.events.put(("sources", version, watched.copy()))
                            self.events.put(("block", version, block))
                    query = self.asset_query
                    if stop.is_set() or (not query.endswith(".m3") and time.monotonic() - self.asset_query_since < 0.15):
                        query = ""
                    return query, publish

                watched = {}
                def wait_for_module():
                    if os.getenv("SC2_ACCEL_PHASED_INDEX")=="1":
                        limit=time.monotonic()+60
                        while not stop.is_set() and time.monotonic()<limit:
                            if self.asset_query or self.module_ready.wait(.1):
                                break

                for rows in batches(self.document, installed, priority=priority,
                                    cancelled=stop.is_set, watched=watched,
                                    before_dependencies=wait_for_module):
                    if stop.is_set():
                        return
                    if rows:
                        block = (
                            rows,
                            native.SearchIndex([searchable(row) for row in rows]),
                        )
                        if stop.is_set():
                            return
                        count += len(rows)
                        self.events.put(("sources", version, watched.copy()))
                        self.events.put(("block", version, block))
                if stop.is_set():
                    return
                self.events.put(("sources", version, watched.copy()))
                record("index-complete", version=version, rows=count)
                self.events.put(("indexed", version, f"В индексе {count}."))
            except Exception as exc:
                self.events.put(("index_error", version, str(exc)[:240]))

        self.index_job = self.indexer.submit(work)

    def open(self):
        if self.window or not self.context:
            return
        if self.layout and self.layout.tree:
            self.layout.restore()
        hwnd, field = self.context
        if not self.valid_doc(hwnd):
            return
        self.index()
        self.open_id = getattr(self, "open_id", 0) + 1
        self.scene_rows = []
        self.results = []
        self._detached=[]
        self._rendered_scope=None
        self.targets = {}
        self.busy = False
        self.window = win = tk.Toplevel(self.root)
        win.withdraw()
        win.title("Поиск — StarCraft II Editor")
        win.geometry("840x460")
        win.protocol("WM_DELETE_WINDOW", self.dismiss)
        win.bind("<Escape>", lambda _: self.dismiss())
        module = ui.caption(hwnd).partition(" - [")[0]
        scope = {"Data": "Data", "Triggers": "Триггеры", "UI":"UI"}.get(module, "Модели")
        self.scope = tk.StringVar(
            value="Модели" if field or ui.archive_context(self.pid, hwnd) else scope
        )
        if not field and not ui.archive_context(self.pid, hwnd):
            modes = ttk.Combobox(
                win,
                textvariable=self.scope,
                state="readonly",
                values=("Модели", "Все", "Data", "UI", "Триггеры"),
            )
            modes.pack(anchor="w", padx=8, pady=(8, 0))
            modes.bind("<<ComboboxSelected>>", lambda _: self.change_scope())
        self.query = tk.StringVar()
        self.feedback = tk.StringVar(value=self.status)
        search = ttk.Entry(win, textvariable=self.query)
        search.pack(fill="x", padx=8, pady=8)
        self.installed_option = ttk.Checkbutton(
            win,
            text="Искать также в других установленных модах",
            variable=self.installed,
            command=self.index,
        )
        self.installed_option.pack(anchor="w", padx=8)
        self.installed_option.state(
            ["!disabled" if self.scope.get() == "Модели" else "disabled"]
        )
        self.table = ttk.Treeview(
            win,
            columns=("type", "name", "path", "source"),
            show="headings",
            selectmode="browse",
        )
        for key, label, width in [
            ("type", "Тип", 72),
            ("name", "Имя / ID", 160),
            ("path", "Путь", 365),
            ("source", "Источник", 210),
        ]:
            self.table.heading(key, text=label)
            self.table.column(key, width=width)
        self.table.pack(fill="both", expand=True, padx=8)
        self.table.bind("<Double-1>", lambda _: self.apply())
        self.table.bind("<Return>", lambda _: self.apply())
        buttons = ttk.Frame(win)
        buttons.pack(fill="x", padx=8, pady=6)
        ttk.Button(
            buttons,
            text="Выбрать"
            if field or ui.archive_context(self.pid, hwnd)
            else "Выделить объект / скопировать значение",
            command=self.apply,
        ).pack(side="left")
        if module in ("UI","Triggers") and not field:
            ttk.Button(buttons,text="Перейти по пути",command=self.navigate).pack(side="left",padx=4)
        if ui.caption(hwnd).startswith("Cutscenes - ["):
            ttk.Button(
                buttons, text="Найти в дереве моделей", command=self.filter_cutscene
            ).pack(side="left", padx=4)
            ttk.Button(buttons, text="Добавить в сцену", command=self.add_model).pack(
                side="left"
            )
        if field:
            ttk.Button(buttons, text="Штатный Browse", command=self.original).pack(
                side="left", padx=6
            )
        ttk.Label(buttons, textvariable=self.feedback, wraplength=500).pack(
            side="right"
        )
        self.query.trace_add("write", lambda *_: self.search())
        win.update_idletasks()
        ui.set_long(ui.ancestor(win.winfo_id(), 2), -8, hwnd)
        win.deiconify()
        search.focus_set()
        self.scene_title = None
        self.scene_version = 0
        self.refresh_scene()

    def refresh_scene(self):
        hwnd = self.context[0]
        title = ui.caption(hwnd)
        if title == self.scene_title:
            return
        self.scene_title = title
        self.scene_version += 1
        self.scene_rows = []
        self.targets = {}
        self.search()
        if title.startswith("Cutscenes - ["):
            token = (self.open_id, title, self.scene_version)

            def load_scene():
                try:
                    if not self.window or token != (self.open_id,self.scene_title,self.scene_version):
                        return
                    items = ui.scene_items(self.pid, hwnd)
                    targets = {
                        (tree, i): item for i, (tree, label, item) in enumerate(items)
                    }
                    rows = [
                        ("Объект сцены", label, "", "Текущая сцена", str(i))
                        for i, (_, label, _) in enumerate(items)
                    ]
                    self.events.put(("scene", token, (rows, targets)))
                except Exception as exc:
                    self.events.put(("scene_error", token, str(exc)[:180]))

            self.scenes.submit(load_scene)

    def change_scope(self):
        self.installed_option.state(
            ["!disabled" if self.scope.get() == "Модели" else "disabled"]
        )
        self.search()

    def search(self, preserve=False):
        self.generation += 1
        generation = self.generation
        if not preserve:
            self.last_input = time.perf_counter()
            budget.interact(.055)
            # Hide old IDs immediately. Retain at most one screen of detached
            # rows until the matching generation arrives or the window closes.
            if self.results:
                selected=self.table.selection()
                if selected:
                    self.table.selection_remove(*selected)
                self.table.focus("")
                self.table.detach(*self.table.get_children())
                self._detached=self.results
                self.results=[]
        terms = self.query.get().casefold().replace("\\", "/").split()
        query_path = " ".join(terms) if self.scope.get() == "Модели" else ""
        if self.asset_query != query_path:
            self.asset_query_since = time.monotonic()
            self.asset_query = query_path
        blocks = tuple(self.blocks)
        scene = list(self.scene_rows)
        field = self.context[1] or ui.archive_context(self.pid, self.context[0])
        if self.search_job:
            self.search_job.cancel()

        scope = self.scope.get()
        query = self.query.get()
        key = (self.signature, self.version)
        models=scope=="Модели"
        self.request_document(None if models else key)

        def find():
            if getattr(self,"plan","auto")=="off":
                self.events.put(("search_error",generation,"Индекс отключён для замеров"))
                return
            if scope != "Модели":
                try:
                    library=self.prepare_saved(key)
                    if generation != self.generation:
                        return
                    hits = []
                    paths = {}
                    for i in library.interactive_search(query,scope,cancelled=lambda:generation!=self.generation):
                        domain, ident, title, _, source, asset, _, component = (
                            library.rows[i]
                        )
                        path = library.paths.get(i)
                        hit = (domain,ident," > ".join(path) if path else asset or component,source,title)
                        hits.append(hit)
                        if path:
                            paths[hit]=path if hit not in paths else None
                    self.events.put(("module_paths",generation,paths))
                    self.events.put(("results", generation, hits))
                except Exception as exc:
                    self.events.put(("search_error", generation, str(exc)))
                return
            hits = [r for r in scene if all(t in searchable(r) for t in terms)]
            seen = set()
            for rows, index in blocks:
                if generation != self.generation:
                    return
                # Continue past the first page when earlier candidates were
                # duplicates or lacked a value for the requested field.
                positions=(index.iter_positions(terms,cancelled=lambda:generation!=self.generation)
                           if terms else range(len(rows)))
                for i in positions:
                    row = rows[i]
                    if not field or row[2]:
                        identity = tuple(row)
                        if identity not in seen:
                            hits.append(row)
                            seen.add(identity)
                        if len(hits) >= 400:
                            break
                if len(hits) >= 400:
                    break
            self.events.put(("results", generation, hits[:400]))

        def timed_search():
            started=time.perf_counter()
            try:
                find()
            except InterruptedError:
                return
            finally:
                if self.diagnostic:
                    record("search-complete", version=generation, elapsed=time.perf_counter()-started,
                           stale=generation!=self.generation)

        target=self.finder
        if models and os.getenv("SC2_ACCEL_SEPARATE_MODELS","1")=="1":
            if getattr(self,"_model_finder",None) is None:
                self._model_finder=ThreadPoolExecutor(1,thread_name_prefix="model-results")
            target=self._model_finder
        self.search_job = target.submit(timed_search)
        if getattr(self.events,"enabled",False):
            return
        # Tk stays on the UI thread. Windows can round a 5 ms timer up to
        # a whole scheduler tick. Give short queries a bounded chance to
        # complete between UI events, then fall back to the regular timer.
        self.root.after_cancel(self.timer)
        until=time.perf_counter()+.002
        def dispatch(remaining=20):
            if (not self.window or generation!=self.generation or self.search_job.done()):
                self.poll()
            elif remaining and time.perf_counter()<until:
                self.timer=self.root.after(0,dispatch,remaining-1)
            else:
                self.timer=self.root.after(15,self.poll)
        self.timer=self.root.after_idle(dispatch)

    def navigate(self):
        if self.busy or not self.window:
            return
        sel=self.table.selection()
        row=self.results[int(sel[0])] if sel and self.results else None
        parts=self.module_paths.get(row) if row else None
        if row and not parts:
            self.feedback.set("Для этой записи нет однозначного пути.")
            return
        if not parts:
            parts=tuple(v.strip() for v in self.query.get().split(">"))
        if not parts or not all(parts):
            self.feedback.set("Выберите строку или введите полный путь через >")
            return
        frame=self.context[0]
        if not self.valid_doc(frame):
            self.feedback.set("Документ изменился.")
            return
        document,signature=self.document,self.signature
        watched,installed=self.watched.copy(),self.installed.get()
        token,version,generation=self.open_id,self.version,self.generation
        filename=self.filename
        def cancelled():
            return (self.closed or not self.window or token!=self.open_id or
                    generation!=self.generation or version!=self.version)
        def select():
            try:
                try:
                    valid=(signature is not None and
                           (str(document),source_stamp(document),installed)==signature and
                           current_sources({p:v for p,v in watched.items() if p!=document}))
                except OSError:
                    valid=False
                if not valid:
                    self.events.put(("outdated",version,None))
                    raise ValueError("Файл изменился. Повторите выбор после обновления.")
                if cancelled():
                    raise InterruptedError("Выбор изменился.")
                ui.navigate_module(self.pid,frame,filename,parts,cancelled)
                self.events.put(("applied",token,None))
            except Exception as exc:
                self.events.put(("applied",token,str(exc)[:180]))
        self.busy=True
        self.scenes.submit(select)

    def apply(self):
        if self.busy:
            return
        sel = self.table.selection()
        if not sel or not self.results:
            return
        row = self.results[int(sel[0])]
        hwnd, field = self.context
        if not self.valid_doc(hwnd):
            self.feedback.set("Документ изменился. Откройте поиск снова.")
            return
        try:
            if row[0] != "Объект сцены" and (self.source_signature() != self.signature or not current_sources(self.watched)):
                self.index()
                self.feedback.set(
                    "Карта обновлена. Повторите выбор после обновления индекса."
                )
                return
            if ui.archive_context(self.pid, hwnd) or (
                field and ui.cls(field[0]) == "Static"
            ):
                if not row[2]:
                    return
                if field and ui.field_context(self.pid, hwnd) != field:
                    raise ValueError("Поле модели изменилось.")
                previous = (
                    {h for h, _ in frames(self.desk, self.pid, False)}
                    if field
                    else set()
                )
                record("browse-request", pid=self.pid, existing=not bool(field))
                if field and not ui.post(field[1], 0x00F5, 0, 0):
                    raise ValueError("Редактор не открыл Browse.")
                token = self.open_id
                filename = self.filename

                def select_file():
                    try:
                        browser = hwnd
                        if field:
                            deadline = time.monotonic() + 120
                            while (
                                time.monotonic() < deadline
                                and self.window
                                and self.open_id == token
                            ):
                                candidates = [
                                    h
                                    for h, title in frames(self.desk, self.pid, False)
                                    if title == "Archive Browser"
                                    and h not in previous
                                    and ui.linked_to(h, self.pid, filename)
                                    and ui.archive_context(self.pid, h)
                                ]
                                browser = (
                                    candidates[0] if len(candidates) == 1 else None
                                )
                                if browser:
                                    break
                                time.sleep(0.1)
                            if not browser:
                                raise ValueError("Штатное окно Browse не найдено.")
                        if self.window and self.open_id == token:
                            record("browse-ready", pid=self.pid)
                            ui.choose_archive_path(
                                self.pid,
                                browser,
                                row[2],
                                filename,
                                lambda: self.window is None or self.open_id != token,
                            )
                            record("browse-highlighted", pid=self.pid)
                            self.events.put(("applied", token, None))
                    except Exception as exc:
                        self.events.put(("applied", token, str(exc)[:240]))

                self.busy = True
                self.feedback.set("Выделяю файл в Archive Browser…")
                self.scenes.submit(select_file)
            elif field:
                ui.apply_path(self.pid, hwnd, field[0], field[2], row[2])
                self.dismiss()
            elif row[0] == "Объект сцены":
                token = self.open_id
                generation = self.scene_version

                def choose():
                    try:
                        tree, item = next(
                            (tree, item)
                            for (tree, i), item in self.targets.items()
                            if i == int(row[4])
                        )
                        if not self.window or token != self.open_id or generation != self.scene_version:
                            raise ValueError("Сцена изменилась.")
                        ui.select_scene_item(self.pid, hwnd, tree, item)
                        self.events.put(("applied", token, None))
                    except Exception as exc:
                        self.events.put(("applied", token, str(exc)[:180]))

                self.busy = True
                self.scenes.submit(choose)
            else:
                self.window.clipboard_clear()
                self.window.clipboard_append(row[1] or row[2])
                self.feedback.set("Скопировано: " + (row[1] or row[2]))
        except Exception as exc:
            self.feedback.set(str(exc)[:240])

    def add_model(self, branch=None, original_row=None, original_title=None):
        if self.busy or not self.table.selection():
            return
        row = self.results[int(self.table.selection()[0])]
        hwnd, _ = self.context
        title = ui.caption(hwnd)
        if original_row is not None and (original_row != row or original_title != title):
            self.feedback.set("Выбранная строка или сцена изменилась.")
            return
        if self.scope.get() != "Модели" or row[0] != "Model":
            self.feedback.set("Выберите строку Model с ID.")
            return
        if not self.valid_doc(hwnd):
            self.feedback.set("Документ изменился.")
            return
        token, filename = self.open_id, self.filename
        self.busy = True
        self.feedback.set("Выбираю модель в дереве Cutscenes…")

        def add():
            try:
                ui.add_catalog_model(
                    self.pid,
                    hwnd,
                    filename,
                    row[1],
                    row[4],
                    lambda: self.window is None or self.open_id != token,
                    branch,
                )
                self.events.put(("applied", token, None))
            except ui.ModelBranches as exc:
                self.events.put(("model_branches", token, (row, title, exc.branches)))
            except Exception as exc:
                self.events.put(("applied", token, str(exc)[:240]))

        self.scenes.submit(add)

    def filter_cutscene(self):
        if self.scope.get() != "Модели":
            self.feedback.set("Выберите раздел Модели.")
            return
        selected = self.table.selection()
        if not selected or not self.results:
            return
        row = self.results[int(selected[0])]
        hwnd, _ = self.context
        if row[0] == "Объект сцены" or not self.valid_doc(hwnd):
            return
        try:
            ui.cutscene_filter(self.pid, hwnd, row[1] or Path(row[2]).stem)
            self.dismiss()
        except ValueError as exc:
            self.feedback.set(str(exc))

    def original(self):
        if self.busy:
            return
        hwnd, field = self.context
        if self.valid_doc(hwnd) and ui.field_context(self.pid, hwnd) == field:
            self.dismiss()
            ui.post(field[1], 0x00F5, 0, 0)

    def dismiss(self):
        self.request_document(None)
        self.generation += 1
        if self.window:
            self.window.destroy()
        self.window = None
        self._detached=[]
        self.results=[]
        self.anchor = None
        self.root.withdraw()

    def close(self):
        if self.closed:
            return
        self.closed = True
        self.request_document(None)
        if self.layout:
            self.layout.restore()
        self.index_stop.set()
        self.generation += 1
        self.indexer.shutdown(wait=False, cancel_futures=True)
        self.finder.shutdown(wait=False, cancel_futures=True)
        if getattr(self,"_model_finder",None) is not None:
            self._model_finder.shutdown(wait=False,cancel_futures=True)
        self.scenes.shutdown(wait=False, cancel_futures=True)
        try:
            if getattr(self.events,"close",None):
                self.events.close(self.root.destroy)
            else:
                self.root.destroy()
        except tk.TclError:
            pass


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("map", type=Path)
    parser.add_argument("--caption")
    parser.add_argument("--private", action="store_true")
    parser.add_argument("--session", type=Path)
    parser.add_argument("--instance")
    args = parser.parse_args()
    run_picker(
        args.pid, args.map, args.caption, args.private, args.session, args.instance
    )


def run_picker(
    pid,
    document,
    caption=None,
    private=False,
    session=None,
    instance=None,
    early_index=False,
    warm=None,
    priority=None,
    observations=None,
):
    kernel.OpenProcess.argtypes = [w.DWORD, w.BOOL, w.DWORD]
    kernel.OpenProcess.restype = w.HANDLE
    kernel.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
    kernel.CloseHandle.argtypes = [w.HANDLE]
    handle = kernel.OpenProcess(0x100000 | 0x1000, False, pid)
    if not handle:
        return
    try:
        path = c.create_unicode_buffer(32768)
        size = w.DWORD(len(path))
        kernel.QueryFullProcessImageNameW.argtypes = [
            w.HANDLE,
            w.DWORD,
            w.LPWSTR,
            c.POINTER(w.DWORD),
        ]
        from core import GAME

        if (
            not kernel.QueryFullProcessImageNameW(handle, 0, path, c.byref(size))
            or Path(path.value).resolve()
            != (GAME / "Support64/SC2Editor_x64.exe").resolve()
        ):
            return
        root = tk.Tk()
        root.withdraw()
        picker = Picker(
            root,
            pid,
            document.resolve(strict=True),
            caption or document.name,
            private,
            session,
            instance,
            warm,
            priority,
        )
        picker.observations = observations
        picker.process = handle
        try:
            if early_index and picker.plan not in ("ready","idle","off","on-demand"):
                if picker.plan!="auto" or os.getenv("SC2_ACCEL_START_MODULE")!="Terrain":
                    picker.index()
            root.mainloop()
        finally:
            picker.close()
    finally:
        kernel.CloseHandle(handle)


if __name__ == "__main__":
    main()
