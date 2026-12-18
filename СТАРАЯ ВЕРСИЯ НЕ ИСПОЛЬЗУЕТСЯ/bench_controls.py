import ctypes as c
from collections import deque
import threading
import time
from contextlib import contextmanager

import modules
import picker_windows as ui


@contextmanager
def control_population(receipt, module, start, samples, reserve_list=False):
    """Sample item counts out of band. Record observed changes and timeouts."""
    stop = threading.Event()

    def observe():
        last = {}
        reserved = set()
        try:
            with modules.private_desktop(receipt) as desk:
                while not stop.is_set():
                    windows = [
                        h
                        for h, t in modules.frames(desk, receipt["pid"], False)
                        if t.startswith(module + " - ")
                    ]
                    if len(windows) == 1:
                        for h in ui.children(windows[0]):
                            cls = ui.cls(h)
                            msg = {
                                "SysTreeView32": 0x1105,
                                "SysListView32": 0x1004,
                            }.get(cls)
                            if msg is None:
                                continue
                            if (
                                reserve_list
                                and module == "Cutscenes"
                                and cls == "SysListView32"
                                and h not in reserved
                                and ui.control_id(h) == 26
                                and not ui.visible(h)
                                and not ui.get_long(h, -16) & 0x1000
                            ):
                                # LVM_SETITEMCOUNT is a capacity hint only for a non-owner-data list.
                                reserved.add(h)
                                reply = c.c_size_t()
                                ok = ui.send(h, 0x102F, 16384, 0, 2, 20, c.byref(reply))
                                samples.append(
                                    {
                                        "seconds": time.perf_counter() - start,
                                        "hwnd": h,
                                        "reserveDelivered": bool(ok),
                                        "reserveResult": reply.value,
                                    }
                                )
                            value = c.c_size_t()
                            ok = ui.send(h, msg, 0, 0, 2, 10, c.byref(value))
                            count = value.value if ok else None
                            if h in last and last[h] == count:
                                continue
                            last[h] = count
                            samples.append(
                                {
                                    "seconds": time.perf_counter() - start,
                                    "hwnd": h,
                                    "id": ui.control_id(h),
                                    "class": cls,
                                    "items": count,
                                    "visible": bool(ui.visible(h)),
                                }
                            )
                    stop.wait(0.1)
        except Exception as exc:
            samples.append({"error": str(exc)})

    thread = threading.Thread(target=observe, daemon=True)
    thread.start()
    try:
        yield
    finally:
        stop.set()
        thread.join()


def select_named_leaf(hwnd, pid, expected, timeout=20):
    """Select one visible tree's named leaf and verify its native caret and label."""
    if ui.pid_of(hwnd) != pid or not modules.map_caption(ui.caption(hwnd)):
        raise ValueError("No matching module document")
    begin = time.monotonic()
    end = begin + timeout
    observed, pending = [], deque()
    trees = [h for h in ui.children(hwnd)
             if ui.cls(h) == "SysTreeView32" and ui.visible(h) and ui.enabled(h)]
    project_trees = [h for h in trees if ui.control_id(h) == 28]
    for hwnd_tree in (project_trees if expected is not None and project_trees else trees):
        native = ui.NativeTree(hwnd_tree)
        caret = ui.tree_message(hwnd_tree, 0x110A, 9)
        pending.append((native, iter(native.children()), caret))
    visited = 0
    while pending and time.monotonic() < end:
        # Trigger names are resolved breadth-first. For the specific UI
        # animation, inspect one layout at a time instead of walking every
        # top-level screen before visiting a single animation.
        tree, siblings, caret = pending[0]
        node = next(siblings, None)
        if node is None:
            pending.popleft()
            continue
        visited += 1
        if expected is None:
            children = iter(tree.children(node))
            first = next(children, None)
            if first is not None:
                from itertools import chain
                pending.appendleft((tree, chain((first,),children), caret))
                continue
        label = tree.label(node).strip()
        if len(observed) < 30:
            observed.append((ui.control_id(tree.tree), label))
        if expected is not None:
            if label.casefold()=="built-in":
                continue
            pending.append((tree,iter(tree.children(node)),caret))
            if not label or label.casefold() not in expected:
                continue
        elif label != "ShowAnimation [Animation]":
            continue
        resolved = time.monotonic()
        if node == caret:
            parent = ui.tree_message(tree.tree, 0x110A, 3, node)
            # A map may have a single top-level trigger already selected.
            # SelectItem(NULL) clears the caret before the verified reselection.
            ui.tree_message(tree.tree, 0x110B, 9, parent)
            if ui.tree_message(tree.tree, 0x110A, 9) != parent:
                continue
        ui.tree_message(tree.tree, 0x110B, 9, node)
        if ui.tree_message(tree.tree, 0x110A, 9) == node and tree.label(node).strip() == label:
            return {"treeControlId": ui.control_id(tree.tree), "selectedLabel": label,
                    "selectedPath":ui.native_branch(tree,node),
                    "nodesVisited":visited,"enumerationSeconds":resolved-begin,
                    "selectionSeconds":time.monotonic()-resolved,
                    "verification":"caret+label only"}
    raise ValueError(f"No matching native tree selection after {visited} nodes. Observed {observed}")



def check_catalog_switch(receipt):
    """Use only the owned Cutscenes button, verify rows and restore the tree."""
    with modules.private_desktop(receipt) as desk:
        (frame,) = [
            h for h, title in modules.frames(desk, receipt["pid"])
            if title.startswith("Cutscenes - [") and modules.map_caption(title) in ("seed.sc2map", "seed.sc2mod")
        ]
        controls = ui.children(frame)

        def control(kind, number):
            (result,) = [h for h in controls if ui.cls(h) == kind and ui.control_id(h) == number]
            return result

        table = control("SysListView32", 26)
        tree = control("SysTreeView32", 25)
        toggle = control("Button", 39)

        def count():
            reply = c.c_size_t()
            if not ui.send(table, 0x1004, 0, 0, 2, 30000, c.byref(reply)):
                raise TimeoutError("Catalog row count unavailable")
            return reply.value

        def switch(target, previous):
            if not (ui.visible(toggle) and ui.enabled(toggle) and ui.visible(previous)) or ui.visible(target):
                raise RuntimeError("Unexpected catalog view")
            start = time.perf_counter()
            if not ui.post(toggle, 0xF5, 0, 0):
                raise RuntimeError("Catalog switch command failed")
            while time.perf_counter() - start < 30:
                if ui.visible(target) and not ui.visible(previous):
                    rows = count()
                    return rows, time.perf_counter() - start
                time.sleep(.025)
            raise TimeoutError("Catalog switch timeout")

        expected = count()
        rows, to_table = switch(table, tree)
        restored, to_tree = switch(tree, table)
        if not rows or rows != expected or restored != expected:
            raise RuntimeError(f"Catalog row mismatch: {expected}, {rows}, {restored}")
        return {"rows": rows, "tableSeconds": to_table, "treeSeconds": to_tree}
