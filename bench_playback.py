"""Measure one viewport's Present intervals during native playback on a private desktop."""

import argparse
import ctypes
import json
import math
import os
import shutil
from pathlib import Path
import time

from core import GAME
import modules
import picker_windows as ui
from toolkit import WarmEditor
from bench_load import process_load


def summarize(ticks, frequency):
    intervals = [(b - a) * 1000 / frequency for a, b in zip(ticks, ticks[1:])]
    if not intervals or min(intervals) <= 0:
        raise ValueError("Missing or non-monotonic viewport frames")
    ordered = sorted(intervals)
    tail = ordered[-math.ceil(len(ordered) / 100) :]
    return {
        "frames": len(ticks),
        "averageFps": 1000 * len(intervals) / sum(intervals),
        "p99FrameMs": ordered[math.ceil(0.99 * len(ordered)) - 1],
        "slowestOnePercentMeanMs": sum(tail) / len(tail),
        "over50ms": sum(i > 50 for i in intervals),
        "frameMs": intervals,
    }


def play_command(hwnd):
    bar = modules.get_menu(hwnd)
    for i in range(modules.count(bar)):
        if modules.caption(bar, i) != "Animation":
            continue
        menu = modules.submenu(bar, i)
        for j in range(modules.count(menu)):
            if modules.caption(menu, j) in (
                "Play/Pause",
                "Play / Pause",
                "Play",
                "Play/Pause Scene",
                "Play Scene",
            ):
                return modules.command(menu, j)
    raise RuntimeError("Playback command unavailable")


def scene_time(hwnd):
    for child in ui.children(hwnd):
        if ui.cls(child) == "Static":
            text = ui.caption(child)
            if text.startswith("Scene Time:"):
                return float(text.split(":")[1].strip())
    raise RuntimeError("Scene time unavailable")


def qpc(function):
    value = ctypes.c_longlong()
    if not function(ctypes.byref(value)):
        raise OSError("Performance counter unavailable")
    return value.value


def run(document, backend, destination):
    destination.mkdir(parents=True, exist_ok=False)
    frequency = qpc(ctypes.windll.kernel32.QueryPerformanceFrequency)
    counter = ctypes.windll.kernel32.QueryPerformanceCounter
    editor = WarmEditor()
    report = {
        "map": document.name,
        "backend": backend,
        "secondsPerPass": 30,
        "passes": [],
    }
    report["shaderCache"] = "private worker directory" if os.environ.get("SC2_ACCEL_PRIVATE_SHADER_CACHE") == "1" else "shared Toolkit cache"
    os.environ["SC2_ACCEL_FRAME_TIMING"] = "1"
    try:
        editor.prepare(document, backend, "Triggers")
        editor.execute(
            document,
            backend,
            "scene",
            scene=GAME / "GameCinematicFinalBoss.SC2Cutscene",
        )
        for number in (1, 2):
            editor.scene_frames.clear()
            png = editor.execute(
                document, backend, "frame", camera="Game Camera", time_ms=0
            )
            reference = destination / f"camera-frame-{number}.png"
            shutil.copyfile(png, reference)
            with modules.private_desktop(editor.receipt) as desk:
                (hwnd,) = [
                    h
                    for h, t in modules.frames(desk, editor.receipt["pid"])
                    if t.startswith("Cutscenes - [")
                ]
                (viewport,) = [
                    h
                    for h in ui.children(hwnd)
                    if ui.cls(h) == "GfxViewClass" and ui.control_id(h) == 22
                ]
                command = play_command(hwnd)
                initial = scene_time(hwnd)
                if not modules.post(hwnd, 0x111, command, 0):
                    raise RuntimeError("Playback dispatch failed")
                try:
                    competing = process_load(editor.receipt["pid"])
                    start = qpc(counter)
                    samples = []
                    for i in range(30):
                        time.sleep(
                            max(
                                0,
                                (start + (i + 1) * frequency - qpc(counter))
                                / frequency,
                            )
                        )
                        samples.append(scene_time(hwnd))
                    end = qpc(counter)
                finally:
                    if scene_time(hwnd) > initial:
                        modules.post(hwnd, 0x111, command, 0)
                ticks = []
                for log in editor.session.rglob("*.frames"):
                    for line in log.read_bytes().split(b"\n")[:-1]:
                        t, window, root = map(int, line.split(b","))
                        if window == viewport and root == hwnd and start <= t <= end:
                            ticks.append(t)
                if len(set(samples)) < 2:
                    raise RuntimeError("Scene time did not advance")
                stats = summarize(ticks, frequency)
                if (ticks[-1] - ticks[0]) / frequency < 29:
                    raise RuntimeError("Incomplete 30 second frame stream")
                stats.update(
                    passNumber=number,
                    sceneTimes=samples,
                    viewportSize=ui.bounds(viewport)[2:],
                    pngBytes=reference.stat().st_size,
                    referenceFrame=reference.name,
                )
                stats["otherProcessesBefore"] = competing
                stats["otherProcessesAfter"] = process_load(editor.receipt["pid"])
                report["passes"].append(stats)
    except Exception as exc:
        report["error"] = str(exc)
        raise
    finally:
        try:
            editor.close()
        finally:
            (destination / "result.json").write_text(
                json.dumps(report, indent=2), "utf8"
            )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("map", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--backend", choices=("legacy", "vulkan"), default="vulkan")
    args = parser.parse_args()
    run(args.map.resolve(strict=True), args.backend, args.out)
