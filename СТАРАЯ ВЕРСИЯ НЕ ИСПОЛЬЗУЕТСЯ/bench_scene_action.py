"""Verify the Cutscenes Add action on an owned disposable Toolkit document."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import time

import picker_windows as ui
import modules


def compare_model_lookup(pid, frame, model, pairs=5):
    """Time the same unique path on an already filtered catalog."""
    tree_hwnd, = [h for h in ui.children(frame) if ui.pid_of(h)==pid and ui.visible(h)
                  and ui.cls(h)=="SysTreeView32" and ui.control_id(h)==25]
    tree = ui.NativeTree(tree_hwnd)
    branch = ("Terran","Unit",model)
    names = {model.casefold()}
    old = lambda: ui.find_model_branch(tree,branch,lambda: False)
    def fast():
        hit = ui.catalog_candidate(tree,names,branch)
        return [hit] if hit else []
    count = ui.tree_message(tree_hwnd,0x1105)
    results = []
    for group in range(pairs):
        row = {}
        selected = []
        order = (("old",old),("new",fast))
        for mode,lookup in (reversed(order) if group%2 else order):
            start = time.perf_counter()
            match = lookup()
            row[mode] = time.perf_counter()-start
            if len(match)!=1 or ui.native_branch(tree,match[0][0])!=branch:
                raise RuntimeError("Lookup did not resolve the expected path")
            selected.append(match[0])
        if selected[0]!=selected[1] or ui.tree_message(tree_hwnd,0x1105)!=count:
            raise RuntimeError("Catalog changed during lookup comparison")
        results.append(row)
    return results


def add_model(pid, instance, model, use_picker=False, compare_lookup=False):
    import win32service
    import win32api

    desktop = win32service.GetThreadDesktop(win32api.GetCurrentThreadId())
    if win32service.GetUserObjectInformation(desktop, 2) != "SC2Native-" + instance:
        raise RuntimeError("Probe must run on the worker desktop")
    desk = modules.thread_desk(modules.kernel.GetCurrentThreadId())
    (scene,) = [
        h
        for h, t in modules.frames(desk, pid)
        if t.startswith("Cutscenes - [")
        and modules.map_caption(t) in ("seed.sc2map", "seed.sc2mod")
    ]
    if use_picker:
        timings = {}
        confirmed = ui.add_catalog_model(pid, scene, modules.map_caption(ui.caption(scene)),
                                         model, "", lambda: False, ("Terran", "Unit", model), timings=timings)
        result = {**timings, "model":model, "sceneItem":[confirmed], "method":"picker",
                  "qpcSeconds":time.perf_counter()}
        if compare_lookup:
            from counters import snapshot
            before = snapshot(pid)
            result["lookupPairs"] = compare_model_lookup(pid, scene, model)
            after = snapshot(pid)
            if before and after and before["created"] == after["created"]:
                result["editorLookupMemoryMiB"] = {
                    "beforePairs": before["workingSetMiB"],
                    "afterPairs": after["workingSetMiB"],
                    "peakThroughPairs": after["peakWorkingSetMiB"],
                }
        return result
    filter_start=time.perf_counter()
    ui.cutscene_filter(pid, scene, model)
    filter_sent=time.perf_counter()
    (tree,) = [
        h
        for h in ui.children(scene)
        if ui.cls(h) == "SysTreeView32" and ui.control_id(h) == 25 and ui.visible(h)
    ]
    native = ui.NativeTree(tree)
    from comtypes import COMError
    deadline = time.monotonic() + 25
    while time.monotonic() < deadline:
        try:
            category = [h for h in native.children() if native.label(h).strip() == "Terran"]
            units = [
                h
                for c in category
                for h in native.children(c)
                if native.label(h).strip() == "Unit"
            ]
            matches = [
                h
                for u in units
                for h in native.children(u)
                if native.label(h).strip() == model
            ]
        except (COMError, ui.TreeBusy):
            # The editor can replace filtered tree items while MSAA reads them.
            time.sleep(0.1)
            continue
        if len(matches) == 1:
            break
        time.sleep(0.05)
    else:
        raise RuntimeError("Unique Terran/Unit/" + model + " unavailable")
    matched=time.perf_counter()
    ui.tree_message(tree, 0x110B, 9, matches[0])
    if ui.tree_message(tree, 0x110A, 9) != matches[0]:
        raise RuntimeError("Model selection failed")
    (timeline,) = [
        h
        for h in ui.children(scene)
        if ui.cls(h) == "SysTreeView32" and ui.control_id(h) == 44 and ui.visible(h)
    ]
    native_timeline = ui.NativeTree(timeline)

    def scene_labels():
        stack = list(native_timeline.children())
        labels = []
        while stack:
            node = stack.pop()
            labels.append(native_timeline.label(node))
            stack.extend(native_timeline.children(node))
        return labels

    before = scene_labels()
    (add,) = [
        h
        for h in ui.children(scene)
        if ui.cls(h) == "Button" and ui.caption(h) == "Add" and ui.enabled(h)
    ]
    add_start=time.perf_counter()
    if not ui.post(add, 0xF5, 0, 0):
        raise RuntimeError("Add command failed")
    end = time.monotonic() + 12
    while time.monotonic() < end:
        after = scene_labels()
        added = [
            label
            for label in set(after)
            if model.casefold() in label.casefold()
            and after.count(label) > before.count(label)
        ]
        if added:
            if len(added)!=1 or after.count(added[0])-before.count(added[0])!=1:
                raise RuntimeError("Ambiguous timeline update")
            return {
                "filterDispatchSeconds": filter_sent-filter_start,
                "resolveBranchSeconds": matched-filter_sent,
                "selectAndReadTimelineSeconds": add_start-matched,
                "addToConfirmationSeconds": time.perf_counter()-add_start,
                "model": model,
                "sceneItem": sorted(added),
                "qpcSeconds": time.perf_counter(),
            }
        time.sleep(0.05)
    windows=[t for _,t in modules.frames(desk,pid,False) if t]
    raise RuntimeError(f"Scene tree did not confirm model addition: {before[:8]} -> {after[:12]}; windows={windows}")


def probe(receipt, directory, *, use_picker=False, module='Cutscenes', trigger_names=None, compare_lookup=False):
    import win32process as wp
    import win32event
    from modules import private_desktop

    # Validate that the worker desktop exists before creating its helper.
    with private_desktop(receipt):
        pass
    info = wp.STARTUPINFO()
    info.lpDesktop = "WinSta0\\SC2Native-" + receipt["instanceId"]
    dest = directory / ("add-model.json" if module == "Cutscenes" else "selection.json")
    args = [
        sys.executable,
        str(Path(__file__).resolve()),
        str(receipt["pid"]),
        receipt["instanceId"],
        str(dest),
    ]
    if module != "Cutscenes":
        args.extend(["--module", module])
        if trigger_names is not None:
            (directory / "trigger-names.json").write_text(json.dumps(sorted(trigger_names)), "utf8")
    if use_picker:
        args.append("--picker")
    if compare_lookup:
        args.append("--compare-lookup")
    begin=time.perf_counter()
    proc, thr, *_ = wp.CreateProcess(
        sys.executable,
        subprocess.list2cmdline(args),
        None,
        None,
        False,
        subprocess.CREATE_NO_WINDOW,
        None,
        str(Path(__file__).parent),
        info,
    )
    thr.Close()
    try:
        if win32event.WaitForSingleObject(proc, 240000 if compare_lookup else 60000) != 0:
            import win32api

            win32api.TerminateProcess(proc, 1)
            raise TimeoutError("Model action timeout")
        result = json.loads(dest.read_text("utf8"))
        if "error" in result:
            raise RuntimeError(result["error"])
        result["helperStartSeconds"]=result.pop("helperReadyQpc")-begin
        return result
    finally:
        proc.Close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pid", type=int)
    parser.add_argument("instance")
    parser.add_argument("result", type=Path)
    parser.add_argument("--picker", action="store_true")
    parser.add_argument("--compare-lookup", action="store_true")
    parser.add_argument("--module", choices=("Cutscenes","UI","Triggers"), default="Cutscenes")
    args = parser.parse_args()
    ready=time.perf_counter()
    try:
        if args.module == "Cutscenes":
            result = add_model(args.pid, args.instance, "Marine", args.picker, args.compare_lookup)
        else:
            import win32service
            import win32api
            from bench_controls import select_named_leaf
            desktop = win32service.GetThreadDesktop(win32api.GetCurrentThreadId())
            if win32service.GetUserObjectInformation(desktop, 2) != "SC2Native-" + args.instance:
                raise RuntimeError("Module action must run on its worker desktop")
            desk = modules.thread_desk(modules.kernel.GetCurrentThreadId())
            (frame,) = [h for h,t in modules.frames(desk, args.pid)
                        if t.startswith(args.module + " - [") and modules.map_caption(t) in ("seed.sc2map","seed.sc2mod")]
            names = None
            if args.module == "Triggers":
                names = set(json.loads(args.result.with_name("trigger-names.json").read_text("utf8")))
            result = select_named_leaf(frame, args.pid, names, timeout=45 if names is None else 20)
            result["qpcSeconds"] = time.perf_counter()
            import picker_windows as ui
            tree = next((h for h in ui.children(frame) if ui.control_id(h)==result["treeControlId"]
                         and ui.cls(h)=="SysTreeView32" and ui.visible(h)),None)
            if tree:
                ui.tree_message(tree,0x1105)
            if tree and ui._catalog_prop(tree,"SC2AccelModulePathV5"):
                started=time.perf_counter()
                native=ui.NativeTree(tree)
                node=ui.module_candidate(native,result["selectedPath"])
                if not node or node!=ui.tree_message(tree,0x110A,9):
                    raise RuntimeError("Module lookup differs from native selection")
                result["verifiedPathLookupSeconds"]=time.perf_counter()-started
    except Exception as exc:
        result = {"error": str(exc)}
    result["helperReadyQpc"]=ready
    args.result.write_text(json.dumps(result), "utf8")
