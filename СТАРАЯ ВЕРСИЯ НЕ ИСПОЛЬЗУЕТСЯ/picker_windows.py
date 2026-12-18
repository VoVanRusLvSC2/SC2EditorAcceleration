"""Read and update only standard controls belonging to the launched editor."""

import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import time
import os

from modules import Callback, api, enabled, get_pid, get_text, map_caption, visible

enum_children = api("EnumChildWindows", w.BOOL, w.HWND, Callback, w.LPARAM)
class_name = api("GetClassNameW", c.c_int, w.HWND, w.LPWSTR, c.c_int)
control_id = api("GetDlgCtrlID", c.c_int, w.HWND)
owner = api("GetWindow", w.HWND, w.HWND, w.UINT)
ancestor = api("GetAncestor", w.HWND, w.HWND, w.UINT)
foreground = api("GetForegroundWindow", w.HWND)
rect = api("GetWindowRect", w.BOOL, w.HWND, c.POINTER(w.RECT))
send = api(
    "SendMessageTimeoutW",
    w.LPARAM,
    w.HWND,
    w.UINT,
    w.WPARAM,
    w.LPARAM,
    w.UINT,
    w.UINT,
    c.POINTER(c.c_size_t),
)
post = api("PostMessageW", w.BOOL, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
get_long = api("GetWindowLongPtrW", c.c_ssize_t, w.HWND, c.c_int)
set_long = api("SetWindowLongPtrW", c.c_ssize_t, w.HWND, c.c_int, c.c_ssize_t)
position = api(
    "SetWindowPos", w.BOOL, w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT
)
show = api("ShowWindow", w.BOOL, w.HWND, c.c_int)


def pid_of(hwnd):
    pid = w.DWORD()
    get_pid(hwnd, c.byref(pid))
    return pid.value


def caption(hwnd):
    text = c.create_unicode_buffer(2048)
    get_text(hwnd, text, len(text))
    return text.value


def cls(hwnd):
    buf = c.create_unicode_buffer(128)
    class_name(hwnd, buf, len(buf))
    return buf.value


def children(hwnd):
    out = []

    @Callback
    def visit(h, _):
        out.append(h)
        return True

    enum_children(hwnd, visit, 0)
    return out


def bounds(hwnd):
    box = w.RECT()
    if not rect(hwnd, c.byref(box)):
        raise OSError("Окно закрыто")
    return box.left, box.top, box.right - box.left, box.bottom - box.top


def edit_value(hwnd):
    buf = c.create_unicode_buffer(2048)
    result = c.c_size_t()
    if not send(hwnd, 0x000D, len(buf), c.addressof(buf), 2, 200, c.byref(result)):
        return None
    return buf.value


def field_context(pid, dialog):
    if pid_of(dialog) != pid or not enabled(dialog):
        return None
    controls = [(h,cls(h)) for h in children(dialog) if visible(h) and enabled(h) and pid_of(h)==pid]
    buttons = [
        h
        for h,kind in controls
        if kind == "Button"
        and caption(h).replace("&", "").strip()
        in ("Browse...", "Browse…", "Обзор...", "Обзор…")
    ]
    if len(buttons) != 1:
        return None
    candidates = []
    for h,kind in controls:
        if kind != "Edit" or get_long(h, -16) & 0x800:
            continue
        value = edit_value(h)
        if value and value.lower().endswith(".m3"):
            candidates.append((h, value))
    if not candidates and caption(dialog) == "Object Values":
        labels = [(h,text) for h,kind in controls if kind=="Static"
                  and (text := caption(h)).lower().endswith(".m3")]
        if len(labels)==1:
            return labels[0][0], buttons[0], labels[0][1]
    if len(candidates) != 1:
        return None
    return candidates[0][0], buttons[0], candidates[0][1]


def apply_path(pid, dialog, target, previous, path):
    current = field_context(pid, dialog)
    if not current or current[0] != target or current[2] != previous:
        raise ValueError("Поле модели изменилось. Откройте поиск снова.")
    if (
        not path
        or not path.lower().endswith(".m3")
        or Path(path).anchor
        or ".." in Path(path).parts
    ):
        raise ValueError("Требуется путь модели в архиве.")
    buf = c.create_unicode_buffer(path)
    result = c.c_size_t()
    if (
        not send(target, 0x000C, 0, c.addressof(buf), 2, 1000, c.byref(result))
        or not result.value
        or edit_value(target) != path
    ):
        raise ValueError("Редактор не подтвердил значение поля модели.")


def linked_to(hwnd, pid, filename):
    # Modal windows can have intermediate owners. Accept only the current document.
    seen = set()
    while hwnd and hwnd not in seen and pid_of(hwnd) == pid:
        seen.add(hwnd)
        doc = map_caption(caption(hwnd))
        if doc:
            return doc == filename.casefold()
        hwnd = owner(hwnd, 4)
    return False


class TreeBusy(ValueError):
    pass


def tree_message(tree, message, action=0, item=0):
    value = c.c_size_t()
    readonly=message in (0x1105,0x110A,0x112B)
    deadline=time.monotonic()+(8 if readonly else 2)
    while True:
        if send(tree,message,action,item,1 if readonly else 2,2000,c.byref(value)):
            return value.value
        if not readonly or time.monotonic()>=deadline or not pid_of(tree):
            break
        time.sleep(.1)
    raise TreeBusy("Дерево редактора занято.")


_access_interface=None

def access_interface():
    # Cache only the Python definition of the COM interface. Every tree
    # still obtains its own object from the window and calling apartment.
    global _access_interface
    current=_access_interface
    cache=os.getenv("SC2_ACCEL_ACCESS_TYPE","1")=="1"
    if cache and current is not None:
        return current
    from comtypes.client import GetModule
    current=GetModule("oleacc.dll").IAccessible
    if cache:
        _access_interface=current
    return current


class NativeTree:
    def __init__(self, tree):
        accessible = access_interface()
        self.tree = tree
        self.access = c.POINTER(accessible)()
        get = c.oledll.oleacc.AccessibleObjectFromWindow
        get.argtypes = [
            w.HWND,
            w.DWORD,
            c.POINTER(type(accessible._iid_)),
            c.POINTER(c.POINTER(accessible)),
        ]
        get(tree, 0xFFFFFFFC, c.byref(accessible._iid_), c.byref(self.access))

    def children(self, parent=0):
        item = tree_message(self.tree, 0x110A, 4 if parent else 0, parent)
        seen = set()
        while item and item not in seen:
            seen.add(item)
            yield item
            item = tree_message(self.tree, 0x110A, 1, item)

    def label(self, item):
        ident = tree_message(self.tree, 0x112B, item, 0)
        return (self.access.accName[ident] or "") if ident else ""


def scene_items(pid, scene):
    title = caption(scene)
    if pid_of(scene) != pid or not title.startswith("Cutscenes - ["):
        return []
    active = title.rpartition(" > ")[2].partition("] - StarCraft II Editor")[0]
    if not active:
        return []
    trees = {
        control_id(h): h for h in children(scene)
        if cls(h) == "SysTreeView32" and visible(h)
    }
    hwnd = trees.get(33)
    roots = []
    if hwnd:
        tree = NativeTree(hwnd)
        roots = [
            node for folder in tree.children() for node in tree.children(folder)
            if tree.label(node) == active
        ]
    if len(roots) == 1:
        stack = list(reversed(list(tree.children(roots[0]))))
    elif 44 in trees:
        # Unsaved scenes may only expose their objects through the active timeline.
        hwnd = trees[44]
        tree = NativeTree(hwnd)
        stack = list(reversed(list(tree.children())))
    else:
        return []
    items = []
    while stack:
        node = stack.pop()
        label = tree.label(node)
        if label:
            items.append((hwnd, label, (node, label, title)))
        stack.extend(reversed(list(tree.children(node))))
    return items


def select_scene_item(pid, scene, tree, item):
    node, label, title = item
    if (
        pid_of(scene) != pid
        or pid_of(tree) != pid
        or ancestor(tree, 2) != scene
        or not visible(tree)
        or caption(scene) != title
        or NativeTree(tree).label(node) != label
    ):
        raise ValueError("Сцена изменилась.")
    tree_message(tree, 0x110B, 9, node)
    if tree_message(tree, 0x110A, 9) != node:
        raise ValueError("Редактор не подтвердил выделение объекта.")


def archive_context(pid, hwnd):
    if pid_of(hwnd) != pid or caption(hwnd) != "Archive Browser":
        return False
    return any(
        cls(h) == "Static" and ".m3" in caption(h).lower() for h in children(hwnd)
    )


def choose_archive_path(pid, hwnd, path, filename, cancelled=lambda: False):
    if not archive_context(pid, hwnd) or not linked_to(hwnd, pid, filename):
        raise ValueError("Окно выбора файла изменилось.")
    parts = Path(path).parts
    if (
        not parts
        or Path(path).anchor
        or ".." in parts
        or not path.lower().endswith(".m3")
    ):
        raise ValueError("Некорректный путь модели.")
    end = time.monotonic() + 60
    while time.monotonic() < end:
        if cancelled() or not linked_to(hwnd, pid, filename):
            raise ValueError("Выбор файла закрыт.")
        views = [(h,cls(h)) for h in children(hwnd) if visible(h) and pid_of(h)==pid]
        trees = [h for h,kind in views if kind == "SysTreeView32"]
        if len(trees) > 1:
            raise ValueError("В Archive Browser выберите режим Tree.")
        if not trees:
            if any(kind == "SysListView32" for _,kind in views):
                raise ValueError("В Archive Browser выберите режим Tree.")
            time.sleep(0.1)
            continue
        try:
            if tree_message(trees[0], 0x1105):
                _select_archive_file(
                    NativeTree(trees[0]), parts, pid, hwnd, filename, cancelled, end
                )
                return
        except TreeBusy:
            pass
        time.sleep(0.1)
    raise TreeBusy("Archive Browser не подтвердил готовность дерева за 60 секунд.")


def _select_archive_file(tree, parts, pid, hwnd, filename, cancelled, deadline=None):
    """Retry only the unfinished level while its ancestor path is unchanged."""
    if deadline is None:
        deadline = time.monotonic() + 60

    def valid():
        if (cancelled() or pid_of(tree.tree)!=pid or ancestor(tree.tree,2)!=hwnd
                or not visible(tree.tree) or not linked_to(hwnd,pid,filename)):
            raise ValueError("Окно выбора файла изменилось.")

    diagnostic = bool(os.getenv("SC2_ACCEL_LAUNCH_LOG"))
    chain = []
    node = 0
    for name in parts:
        valid()
        if node:
            tree_message(tree.tree, 0x1102, 2, node)
        key = name.casefold()
        if diagnostic:
            started = time.perf_counter()
            retries = 0
        prior = None
        while True:
            try:
                matches = []
                observed = []
                for child in tree.children(node):
                    if cancelled():
                        raise ValueError("Выбор файла закрыт.")
                    label = tree.label(child).casefold()
                    observed.append((child,label))
                    if label==key:
                        matches.append(child)
                if len(matches)==1:
                    break
                if len(matches)>1:
                    raise ValueError("Неоднозначный путь в архиве: " + name)
                if (observed and observed==prior) or time.monotonic()>=deadline:
                    raise ValueError("В дереве архива не найден путь: " + name)
                prior = observed
            except TreeBusy:
                if time.monotonic()>=deadline:
                    raise
            if diagnostic:
                retries += 1
            time.sleep(.1)
            valid()
            for item,parent,label in chain:
                if (tree_message(tree.tree,0x110A,3,item)!=parent
                        or tree.label(item).casefold()!=label):
                    raise TreeBusy("Дерево перестроено.")
        if diagnostic:
            from catalog_launch import record
            record("archive-level", pid=pid, depth=len(chain), siblings=len(observed),
                   retries=retries, elapsed=time.perf_counter()-started)
        chain.append((matches[0],node,key))
        node = matches[0]
    valid()
    for item,parent,label in chain:
        if tree_message(tree.tree,0x110A,3,item)!=parent or tree.label(item).casefold()!=label:
            raise TreeBusy("Дерево перестроено.")
    valid()
    tree_message(tree.tree, 0x110B, 9, node)
    if tree_message(tree.tree, 0x110A, 9) != node:
        raise ValueError("Редактор не подтвердил выбор файла.")


def cutscene_filter(pid, hwnd, text):
    if pid_of(hwnd) != pid or not caption(hwnd).startswith("Cutscenes - ["):
        raise ValueError("Окно Cutscenes закрыто.")
    controls = [h for h in children(hwnd) if visible(h) and enabled(h)]
    edits = [h for h in controls if cls(h) == "Edit" and control_id(h) == 40]
    if len(edits) != 1 or not any(
        cls(h) == "SysTreeView32" and control_id(h) == 25 for h in controls
    ):
        raise ValueError("В Cutscenes откройте дерево моделей.")
    target = edits[0]
    if edit_value(target) == text:
        return
    value = c.create_unicode_buffer(text)
    result = c.c_size_t()
    if (
        not send(target, 0x000C, 0, c.addressof(value), 2, 2000, c.byref(result))
        or edit_value(target) != text
    ):
        raise ValueError("Редактор не подтвердил поисковый запрос.")


def tree_rows(tree, cancelled):
    stack = list(tree.children())
    while stack:
        if cancelled():
            raise ValueError("Поиск модели закрыт.")
        node = stack.pop()
        children_ = list(tree.children(node))
        yield node, tree.label(node), bool(children_)
        stack.extend(children_)


class ModelBranches(ValueError):
    def __init__(self, branches):
        super().__init__("Выберите ветвь каталога Cutscenes.")
        self.branches = branches


def native_branch(tree, node):
    parts = []
    seen = set()
    while node and node not in seen:
        seen.add(node)
        parts.append(tree.label(node).strip())
        node = tree_message(tree.tree, 0x110A, 3, node)
    return tuple(reversed(parts))


def find_model_branch(tree, branch, cancelled):
    parent = 0
    for part in branch:
        if cancelled():
            raise ValueError("Сцена изменилась.")
        matches = [(node, label) for node in tree.children(parent)
                   if (label := tree.label(node)).strip() == part]
        if len(matches) > 1:
            raise ValueError("В выбранной ветви несколько одинаковых элементов.")
        if not matches:
            return []
        parent, label = matches[0]
    return [] if not parent or next(iter(tree.children(parent)), None) else [(parent, label)]


class CatalogRequest(c.Structure):
    _fields_ = [("tag", c.c_size_t), ("size", w.DWORD), ("data", c.c_void_p)]


_catalog_prop = api("GetPropW", w.HANDLE, w.HWND, w.LPCWSTR)


def catalog_candidate(tree, names, branch):
    """Ask the attached catalog for one leaf. Verify its live label and path."""
    if not _catalog_prop(tree.tree, "SC2AccelCatalogLookupV1"):
        return None
    fields = tuple(branch) if branch is not None else tuple(sorted(names))
    if not fields or any(not part or "\0" in part for part in fields):
        return None
    if branch is None and not all(part.isascii() for part in fields):
        return None
    payload = (("P" if branch is not None else "N") + "\0" + "\0".join(fields) + "\0").encode("utf-16-le")
    if len(payload) > 4096:
        return None
    buffer = c.create_string_buffer(payload)
    request = CatalogRequest(0x5343324D, len(payload), c.addressof(buffer))
    result = c.c_size_t()
    if not send(tree.tree, 0x004A, 0, c.addressof(request), 2, 2000, c.byref(result)):
        return None
    node = result.value
    if not node:
        return None
    label = tree.label(node)
    if label.strip().casefold() not in names or next(iter(tree.children(node)), None):
        return None
    if branch is not None and native_branch(tree,node) != fields:
        return None
    return (node, label)


def add_catalog_model(pid, scene, filename, ident, display_name, cancelled, branch=None, *, timings=None):
    """Match an exact native leaf and confirm the new object on the scene timeline."""
    if timings is not None:
        started=time.perf_counter()
    from comtypes import COMError

    title = caption(scene)

    def changed():
        return (
            cancelled()
            or pid_of(scene) != pid
            or caption(scene) != title
            or not linked_to(scene, pid, filename)
        )

    if changed():
        raise ValueError("Сцена изменилась.")
    controls = [h for h in children(scene) if visible(h)]
    (assets,) = [
        h for h in controls if cls(h) == "SysTreeView32" and control_id(h) == 25
    ]
    (timeline,) = [
        h for h in controls if cls(h) == "SysTreeView32" and control_id(h) == 44
    ]
    (add,) = [
        h
        for h in controls
        if cls(h) == "Button" and control_id(h) == 38 and caption(h) == "Add"
    ]
    names = {x.strip().casefold() for x in (ident, display_name) if x.strip()}
    asset_tree = NativeTree(assets)
    # The native filter may use the localized display name.
    for query in dict.fromkeys(filter(None, (ident, display_name))):
        if timings is not None:
            begin=time.perf_counter()
            timings["prepareSeconds"]=begin-started
        cutscene_filter(pid, scene, query)
        if timings is not None:
            sent=time.perf_counter()
            timings["filterSendSeconds"]=sent-begin
        deadline = time.monotonic() + 12
        while not changed() and time.monotonic() < deadline:
            count = tree_message(assets, 0x1105)
            if count and (branch is not None or count <= 600):
                try:
                    candidate = catalog_candidate(asset_tree, names, branch) if count <= 600 else None
                    if candidate:
                        matches = [candidate]
                        if timings is not None:
                            timings["catalogLookup"] = True
                    elif branch is not None:
                        matches = find_model_branch(asset_tree, branch, changed)
                        matches = [(node, label) for node, label in matches if label.strip().casefold() in names]
                    else:
                        matches = [
                            (node, label)
                            for node, label, parent in tree_rows(asset_tree, changed)
                            if not parent and label.strip().casefold() in names
                        ]
                        if len(matches) > 1:
                            paths = sorted({native_branch(asset_tree, node) for node, _ in matches})
                            if len(paths) < len(matches):
                                raise ValueError("Несколько моделей имеют одинаковый путь. Выберите модель в штатном дереве.")
                            raise ModelBranches(paths)
                except (COMError, TreeBusy):
                    time.sleep(0.1)
                    continue
                if matches:
                    if timings is not None:
                        matched=time.perf_counter()
                        timings.update(filterToBranchSeconds=matched-sent,treeCount=count)
                    break
            time.sleep(0.1)
        else:
            continue
        break
    else:
        raise ValueError("Однозначная модель не найдена в штатном дереве.")
    if changed():
        raise ValueError("Сцена изменилась.")
    node, label = matches[0]
    tree_message(assets, 0x110B, 9, node)
    if tree_message(assets, 0x110A, 9) != node or not enabled(add):
        raise ValueError("Редактор не подтвердил модель для добавления.")
    timeline_tree = NativeTree(timeline)
    wanted = label.strip().casefold()

    def occurrences():
        return sum(
            text.strip().casefold() == wanted
            for _, text, _ in tree_rows(timeline_tree, cancelled)
        )

    before = occurrences()
    count = tree_message(timeline, 0x1105)
    if timings is not None:
        command=time.perf_counter()
        timings.update(selectAndReadTimelineSeconds=command-matched,before=before)
    if (changed() or tree_message(assets, 0x110A, 9) != node
            or asset_tree.label(node) != label or not enabled(add)):
        raise ValueError("Выбранная модель изменилась.")
    if not post(add, 0xF5, 0, 0):
        raise ValueError("Команда Add недоступна.")
    deadline = time.monotonic() + 15
    while not cancelled() and pid_of(timeline) == pid and time.monotonic() < deadline:
        if tree_message(timeline, 0x1105) > count:
            after = occurrences()
            if after > before:
                if timings is not None:
                    timings.update(addToConfirmationSeconds=time.perf_counter()-command,after=after)
                if after != before + 1:
                    raise ValueError("В сцене появилось несколько объектов с этим именем. Проверьте временную шкалу.")
                return label
        time.sleep(0.1)
    raise ValueError("Команда Add отправлена. Проверьте временную шкалу сцены.")


def module_candidate(tree, parts):
    """Match an exact path in a V5 control. Validate independently through Accessibility."""
    parts=tuple(parts)
    if not _catalog_prop(tree.tree,"SC2AccelModulePathV5"):
        return None
    if not 0 < len(parts) <= 48 or any(not p or "\0" in p for p in parts):
        return None
    raw=("\0".join(parts)+"\0").encode("utf-16-le")
    if len(raw)>4096:
        return None
    buf=c.create_string_buffer(raw)
    req=CatalogRequest(0x53433550,len(raw),c.addressof(buf))
    reply=c.c_size_t()
    if not send(tree.tree,0x4A,0,c.addressof(req),2,2000,c.byref(reply)):
        return None
    node=reply.value
    if node and native_branch(tree,node)==parts:
        return node
    return None


def selected_module_path(tree,node,parts):
    """Preserve the MSAA preflight. Use the owning control for literal labels on readback."""
    if (os.getenv("SC2_ACCEL_NATIVE_READBACK","1")!="1" or
            not _catalog_prop(tree.tree,"SC2AccelSelectedPathV10")):
        return native_branch(tree,node)==tuple(parts)
    parts=tuple(parts)
    if not node or not 0<len(parts)<=48 or any(not p or "\0" in p for p in parts):
        return False
    raw=("\0".join(parts)+"\0").encode("utf-16-le")
    if len(raw)>4096:
        return False
    buf=c.create_string_buffer(raw)
    req=CatalogRequest(0x53435041,len(raw),c.addressof(buf))
    reply=c.c_size_t()
    return bool(send(tree.tree,0x4A,0,c.addressof(req),2,2000,c.byref(reply))
                and reply.value==node)


def _checked_candidate(h, parts, *, selected=False):
    """The owning literal-label tree checks uniqueness and the entire current path."""
    if not 0 < len(parts) <= 48 or any(not part or "\0" in part for part in parts):
        return None
    raw = ("\0".join(parts) + "\0").encode("utf-16-le")
    if len(raw) > 4096:
        return None
    buf = c.create_string_buffer(raw)
    req = CatalogRequest(0x53435041 if selected else 0x53435042, len(raw), c.addressof(buf))
    reply = c.c_size_t()
    if not send(h, 0x4A, 0, c.addressof(req), 2, 2000, c.byref(reply)):
        return None
    return reply.value or None


def navigate_module(pid, frame, filename, parts, cancelled):
    """Select a uniquely resolved branch of the currently displayed document."""
    def valid():
        return (not cancelled() and pid_of(frame) == pid and visible(frame) and enabled(frame)
                and map_caption(caption(frame)) == filename.casefold())

    if not valid():
        raise ValueError("Документ изменился.")
    module = caption(frame).partition(" - [")[0]
    required = {"UI": 18, "Triggers": 28}.get(module)
    trees = [h for h in children(frame) if control_id(h) == required and cls(h) == "SysTreeView32"
             and pid_of(h) == pid and visible(h) and enabled(h)]
    if not required or len(trees) != 1:
        raise ValueError("Штатное дерево недоступно.")
    h = trees[0]
    parts = tuple(parts)

    def same_tree():
        return (valid() and pid_of(h) == pid and ancestor(h, 2) == frame and visible(h)
                and enabled(h) and control_id(h) == required and cls(h) == "SysTreeView32"
                and caption(frame).startswith(module + " - ["))

    native = (os.getenv("SC2_V11_DISPATCH", "1") == "1"
              and os.getenv("SC2_V11_NATIVE_PATH", "1") == "1"
              and os.getenv("SC2_ACCEL_NATIVE_READBACK", "1") == "1")
    probed = native
    if native:
        # Never construct a COM wrapper on a certified path. The probe also gives
        # trees created before their final window title a chance to register.
        tree_message(h, 0x1105)
        if not same_tree():
            raise ValueError("Окно изменилось.")
        native = bool(_catalog_prop(h, "SC2AccelCandidatePathV11")
                      and _catalog_prop(h, "SC2AccelSelectedPathV10"))
    if native:
        node = _checked_candidate(h, parts)
    else:
        tree = NativeTree(h)
        if not probed:
            tree_message(h, 0x1105)
        node = module_candidate(tree, parts)
    if not node:
        raise ValueError("Полный путь не найден или неоднозначен. Проверьте ветвь в редакторе.")
    if not same_tree() or (native and not _catalog_prop(h, "SC2AccelCandidatePathV11")):
        raise ValueError("Окно изменилось.")
    tree_message(h, 0x110B, 9, node)
    ok = same_tree() and tree_message(h, 0x110A, 9) == node
    if ok and native:
        ok = (_catalog_prop(h, "SC2AccelCandidatePathV11")
              and _checked_candidate(h, parts, selected=True) == node and same_tree())
    elif ok:
        ok = selected_module_path(tree, node, parts)
    if not ok:
        raise ValueError("Редактор не подтвердил выбор.")
    return node
