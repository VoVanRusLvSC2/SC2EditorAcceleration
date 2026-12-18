"""Measure one first opening in a fresh Toolkit editor on its private desktop."""
import argparse
import ctypes
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import re
import subprocess
import time
from unittest.mock import patch

from core import GAME
from counters import snapshot
from bench_load import process_load
from direct_open import FLAGS
import modules
from toolkit import WarmEditor

ROOT = Path(__file__).resolve().parent
send = modules.api("SendMessageTimeoutW", w.LPARAM, w.HWND, w.UINT, w.WPARAM,
                   w.LPARAM, w.UINT, w.UINT, ctypes.POINTER(ctypes.c_size_t))


def control_counts(root):
    name_of = modules.api("GetClassNameW", ctypes.c_int, w.HWND, w.LPWSTR, ctypes.c_int)
    enum = modules.api("EnumChildWindows", w.BOOL, w.HWND, modules.Callback, w.LPARAM)
    get_id = modules.api("GetDlgCtrlID", ctypes.c_int, w.HWND)
    counts = []

    @modules.Callback
    def visit(hwnd, _):
        name = ctypes.create_unicode_buffer(128)
        name_of(hwnd, name, len(name))
        message = {"SysTreeView32": 0x1105, "SysListView32": 0x1004}.get(name.value)
        if message:
            value = ctypes.c_size_t()
            if send(hwnd, message, 0, 0, 2, 1500, ctypes.byref(value)):
                counts.append([get_id(hwnd), name.value, value.value])
        return True

    enum(root, visit, 0)
    return sorted(counts)


def run(path, module, label, trace=False, *, baseline=False, add_model=False, profile_controls=False, reserve_list=False, picker_add=False, baseline_data=False, switch_catalog=False, backend="vulkan", compare_lookup=False, boost_open_cpu=False, profile_opening_cpu=False):
    if not re.fullmatch(r"[a-zA-Z0-9_-]+", label):
        raise ValueError("Use a single report label containing letters, digits, hyphens or underscores.")
    out = ROOT/".work/cold-profiles"/label
    out.mkdir(parents=True, exist_ok=False)
    editor = WarmEditor()
    timing = patch.dict(os.environ, SC2_ACCEL_FRAME_TIMING="1")
    timing.start()
    from bench_playback import worker_identity
    from sc2_fps_ab import digest
    report = {"map":path.name, "module":module, "backend":backend}
    try:
        report["source"] = digest(path) if path.is_file() else None
        trigger_names = set()
        if module == "Triggers":
            from core import build, CACHE
            for locale in ("enUS", "ruRU"):
                data, _ = build(path, locale, CACHE)
                for row in data["rows"]:
                    if row[0] == "Trigger":
                        trigger_names.update(v.casefold() for v in (row[1], data["labels"].get(row[4])) if v)
        initial = "Data" if module == "Triggers" else "Triggers"
        editor.prepare(path, backend, initial)
        report.update(worker_identity(editor,backend))
        receipt = editor.receipt
        pid = receipt["pid"]
        marks = {}
        report.update(initial=initial, pid=pid, marks=marks, isolation=receipt.get("desktopObservation"))
        original = modules.frames

        def observe(desk, owner, menu_only=True):
            rows = original(desk, owner, menu_only)
            if module=="Terrain" and not menu_only and begin:
                interval = report.setdefault("terrainSamples", [])
                elapsed = time.perf_counter()-start
                if not interval or elapsed-interval[-1]["seconds"]>=.5:
                    counters = snapshot(pid)
                    if counters and counters["io"] and begin["io"]:
                        interval.append({
                            "seconds": round(elapsed, 3),
                            "cpuSeconds": round(counters["cpuSeconds"]-begin["cpuSeconds"], 3),
                            "readBytes": counters["io"]["readBytes"]-begin["io"]["readBytes"],
                            "workingSetMiB": round(counters["workingSetMiB"], 1),
                        })
            for _, title in rows:
                if title.partition(" - ")[0] == module:
                    marks.setdefault("window", time.perf_counter()-start)
                    if modules.map_caption(title) == "seed.sc2map":
                        marks.setdefault("document", time.perf_counter()-start)
            return rows

        etl = out/"interval.etl"
        if trace:
            subprocess.run(["xperf","-on","PROC_THREAD+LOADER+PROFILE+CSWITCH+DISK_IO+FILE_IO+FILE_IO_INIT",
                            "-stackwalk","Profile","-BufferSize","256","-MinBuffers","128","-MaxBuffers","384",
                            "-f",str(etl)], check=True)
        try:
            report["otherProcessesBefore"]=process_load(pid)
            begin = snapshot(pid)
            tick, freq = ctypes.c_longlong(), ctypes.c_longlong()
            ctypes.windll.kernel32.QueryPerformanceFrequency(ctypes.byref(freq))
            ctypes.windll.kernel32.QueryPerformanceCounter(ctypes.byref(tick))
            start = time.perf_counter()
            from contextlib import nullcontext
            layout = patch("cutscene_layout.CutsceneLayout.observe",return_value=None) if baseline else nullcontext()
            from bench_controls import control_population
            population = control_population(receipt,module,start,report.setdefault("controlSamples",[]),reserve_list) if profile_controls or reserve_list else nullcontext()
            from open_cpu import opening_cpu
            schedule = report["openingSchedule"] = {}
            with opening_cpu(pid, report["created"], boost_open_cpu, schedule) as owned_handle:
                cpu_profile = nullcontext()
                if profile_opening_cpu:
                    from bench_cpu_threads import profile_open_cpu
                    cpu_profile = profile_open_cpu(pid, int(owned_handle), report.setdefault("threadProfile", {}))
                with cpu_profile:
                    with population, layout, patch.object(modules, "frames", observe):
                        report["window"] = modules.modules(editor.session, receipt, module, timeout=240)
                    marks["active"] = time.perf_counter()-start
                    with modules.private_desktop(receipt) as desk:
                        hwnd, = [h for h,t in original(desk,pid)
                                 if t.partition(" - ")[0]==module and modules.map_caption(t)=="seed.sc2map"]
                        reply = ctypes.c_size_t()
                        if not send(hwnd, 0, 0, 0, 2, 15000, ctypes.byref(reply)):
                            raise RuntimeError("UI response timeout")
                        marks["responsive"] = time.perf_counter()-start
            end = snapshot(pid)
            if begin and end:
                report["cpuSeconds"] = end["cpuSeconds"]-begin["cpuSeconds"]
                report["averageCoresToResponsive"] = report["cpuSeconds"] / marks["responsive"]
                report["editorMemoryMiB"] = {
                    "beforeOpen": begin["workingSetMiB"],
                    "responsive": end["workingSetMiB"],
                    "peakThroughResponsive": end["peakWorkingSetMiB"],
                }
                report["processIO"]={key:value-begin["io"][key] for key,value in end["io"].items() if key in begin["io"]}
            if module=="Cutscenes" and add_model:
                from bench_scene_action import probe
                result=probe(receipt,out,use_picker=picker_add,compare_lookup=compare_lookup)
                marks["firstModelAdded"]=result.pop("qpcSeconds")-start
                report["action"]=result
            elif module == "Data":
                state_path = editor.session / "worker.json"
                before_document = json.loads(state_path.read_text("utf-8-sig"))["currentDocument"]
                mode = patch.object(editor, "current_copy_matches", return_value=False) if baseline_data else nullcontext()
                with mode:
                    selected = editor.execute(path, backend, "data", row=("Model", "Marine"))
                after_document = json.loads(state_path.read_text("utf-8-sig"))["currentDocument"]
                report["dataDocumentReopened"] = before_document != after_document
                if not baseline_data and before_document != after_document:
                    raise RuntimeError("Data inspector reopened the document")
                if not (selected.get("identityVerified") and selected.get("totalFields", 0) > 0
                        and (selected.get("catalog"), selected.get("objectId")) == ("Model","Marine")):
                    raise RuntimeError("Data inspector could not verify the Marine object")
                report["action"] = {"catalog": "Model", "selectedId": "Marine", "inspectorVerified": True}
                marks["firstInspectorRead"] = time.perf_counter() - start
            elif module in ("UI", "Triggers"):
                from bench_scene_action import probe
                action = probe(receipt, out, module=module, trigger_names=trigger_names if module == "Triggers" else None)
                mark = "firstInspectorRead" if module == "Data" else "firstTreeSelection"
                marks[mark] = action.pop("qpcSeconds") - start
                report["action"] = action
        finally:
            if trace:
                subprocess.run(["xperf","-stop"], check=True)
        if switch_catalog and module=="Cutscenes":
            from bench_controls import check_catalog_switch
            report["catalogSwitch"]=check_catalog_switch(receipt)
        import picker_windows as ui
        viewport = None
        if module in ("Terrain","Cutscenes"):
            with modules.private_desktop(receipt):
                targets = [h for h in ui.children(hwnd)
                           if ui.cls(h)=="GfxViewClass" and ui.pid_of(h)==pid and ui.ancestor(h,2)==hwnd
                           and (ui.control_id(h)==22 if module=="Cutscenes" else ui.visible(h) and ui.bounds(h)[2]>200)]
                if len(targets)==1:
                    viewport, = targets
                    report.update(viewport=viewport,viewportSize=ui.bounds(viewport)[2:])
        log = next(editor.session.rglob("*.frames"), None)
        if log:
            frames = [line.split(",") for line in log.read_text().split("\n")[:-1]]
            times = [(int(q)-tick.value)/freq.value for q,win,root in frames
                     if viewport and int(win)==viewport and int(root)==hwnd and int(q)>=tick.value]
            if times:
                marks["firstPresent"] = min(times)
        graphics=next(editor.session.rglob("*.graphics.log"),None)
        if graphics:
            events=re.findall(r"device-timing (\d+) (\d+) (\d+) (\d+) status=([0-9a-fA-F]+)", graphics.read_text("utf8",errors="replace"))
            report["deviceCreates"]=[{"beginSeconds":(int(a)-tick.value)/freq.value,
                "durationMs":1000*(int(b)-int(a))/freq.value,"focusWindow":int(focus),
                "rootWindow":int(root),"status":status} for a,b,focus,root,status in events]
        with modules.private_desktop(receipt):
            report["controlsAfterAction" if "action" in report else "controls"] = control_counts(hwnd)
        if trace:
            subprocess.run(["xperf","-merge",str(etl),str(out/"merged.etl")], check=True)
        report["baselineLayout"]=baseline
        report["otherProcessesAfter"]=process_load(pid)
        before = time.perf_counter()
        if module == "Terrain":
            png = editor.execute(path, backend, "terrain")
        elif module == "Cutscenes":
            editor.execute(path, backend, "scene", scene=GAME/"GameCinematicFinalBoss.SC2Cutscene")
            png = editor.execute(path, backend, "frame", camera="Game Camera", time_ms=0)
        else:
            png = None
        if png:
            marks["pngReady"]=time.perf_counter()-start
            report.update(firstActionSeconds=time.perf_counter()-before, verifiedPngBytes=png.stat().st_size)
        if digest(path)!=report["source"] or any(
                report[key]!=value for key,value in worker_identity(editor,backend).items()
                if key in ("pid","instance","created","actualBackend")):
            raise RuntimeError("Editor identity or map changed")
        print(json.dumps(report,ensure_ascii=False),flush=True)
    except Exception as error:
        report["error"] = str(error)
        raise
    finally:
        try:
            editor.close()
        finally:
            timing.stop()
            (out/"result.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("module",choices=FLAGS)
    parser.add_argument("label")
    parser.add_argument("--map",type=Path,default=ROOT/".work/fixtures/DangerZone.SC2Map")
    parser.add_argument("--trace",action="store_true")
    parser.add_argument("--baseline-layout",action="store_true")
    parser.add_argument("--profile-opening-cpu", action="store_true", help="Sample CPU of the owned process and account for its threads")
    parser.add_argument("--parallel-catalog", action="store_true", help="Release retired catalog labels on a background worker")
    parser.add_argument("--boost-open-cpu", action="store_true", help="Raise only the owned worker to Above Normal until its module responds")
    parser.add_argument("--add-model",action="store_true")
    parser.add_argument("--profile-controls",action="store_true")
    parser.add_argument("--reserve-list",action="store_true")
    parser.add_argument("--baseline-data-reopen",action="store_true")
    parser.add_argument("--switch-catalog",action="store_true",help="Verify table and tree after the measured action")
    parser.add_argument("--picker-add",action="store_true",help="Verify the picker selection for Terran/Unit/Marine")
    parser.add_argument("--compare-lookup", action="store_true", help="After adding Marine, verify and time five paired lookups on the same tree")
    parser.add_argument("--backend", choices=("vulkan","legacy"), default="vulkan")
    args = parser.parse_args()
    if args.parallel_catalog:
        os.environ["SC2_ACCEL_PARALLEL_CATALOG"] = "1"
    run(args.map.resolve(strict=True),args.module,args.label,args.trace, baseline=args.baseline_layout,add_model=args.add_model or args.picker_add or args.compare_lookup,profile_controls=args.profile_controls,reserve_list=args.reserve_list,picker_add=args.picker_add or args.compare_lookup,baseline_data=args.baseline_data_reopen,switch_catalog=args.switch_catalog,backend=args.backend,compare_lookup=args.compare_lookup,boost_open_cpu=args.boost_open_cpu,profile_opening_cpu=args.profile_opening_cpu)
