"""Profile a round trip on the native horizontal Terrain viewport scrollbar."""

import argparse
import ctypes as c
from ctypes import wintypes as w
import json
import os
import shutil
from pathlib import Path
import time

from bench_playback import qpc, summarize, worker_identity
import modules as m
import picker_windows as ui
from toolkit import WarmEditor
from bench_load import process_load


class ScrollInfo(c.Structure):
    _fields_ = [
        ("size", w.UINT),
        ("mask", w.UINT),
        ("minimum", c.c_int),
        ("maximum", c.c_int),
        ("page", w.UINT),
        ("pos", c.c_int),
        ("track", c.c_int),
    ]


get_scroll = m.api("GetScrollInfo", w.BOOL, w.HWND, c.c_int, c.POINTER(ScrollInfo))


def position(bar):
    data = ScrollInfo(c.sizeof(ScrollInfo), 0x17)
    if not get_scroll(bar, 2, c.byref(data)):
        raise OSError("Viewport scrollbar is unavailable")
    return data


def move(bar, target):
    parent = ui.ancestor(bar, 1)
    reply = c.c_size_t()
    current = position(bar).pos
    if current == target:
        return current

    def scroll(code):
        before = position(bar).pos
        ok = ui.send(parent, 0x114, code, bar, 1, 3500, c.byref(reply))
        deadline = time.monotonic() + (0.15 if ok else 1)
        while time.monotonic() < deadline:
            time.sleep(0.025)
            observed = position(bar).pos
            if observed != before:
                return observed
        if not ok:
            raise RuntimeError("Terrain did not respond to the scroll command")
        return before

    # wxWidgets may obtain the thumb track position from the physical control.
    # Line commands let its own handler move the viewport and scrollbar together.
    initial = current
    for _ in range(abs(target - current) + 1):
        next_pos = scroll(1 if current < target else 0)
        if next_pos == target:
            return next_pos
        if next_pos == current or abs(target - next_pos) >= abs(target - current):
            break
        current = next_pos
    for action in (5, 4):
        current = scroll(action | ((target & 0xFFFF) << 16))
        if current == target:
            return current
    raise RuntimeError(f"Native scroll from {initial} to {target} ended at {current}")


def enable_scrollbars(hwnd):
    menu = m.get_menu(hwnd)
    for name in ("View", "Show UI", "Show Scroll Bars"):
        (j,) = [i for i in range(m.count(menu)) if m.caption(menu, i) == name]
        if name != "Show Scroll Bars":
            menu = m.submenu(menu, j)
        elif not m.flags(menu, j, 0x400) & 8:
            if not m.post(hwnd, 0x111, m.command(menu, j), 0):
                raise RuntimeError("Cannot display scrollbars")
            time.sleep(0.25)


def run(document, backend, directory):
    directory.mkdir(parents=True, exist_ok=False)
    report = {"map": document.name, "backend": backend, "passes": []}
    editor = WarmEditor()
    report["shaderCache"] = "private worker directory" if os.environ.get("SC2_ACCEL_PRIVATE_SHADER_CACHE") == "1" else "shared Toolkit cache"
    os.environ["SC2_ACCEL_FRAME_TIMING"] = "1"
    counter = c.windll.kernel32.QueryPerformanceCounter
    freq = qpc(c.windll.kernel32.QueryPerformanceFrequency)
    try:
        editor.prepare(document, backend, "Terrain")
        report.update(worker_identity(editor,backend))
        with m.private_desktop(editor.receipt) as desk:
            (hwnd,) = [
                h
                for h, t in m.frames(desk, editor.receipt["pid"])
                if t.startswith("Terrain - [") and m.map_caption(t)=="seed.sc2map"
            ]
            editor.execute(document, backend, "terrain")
            enable_scrollbars(hwnd)
            (viewport,) = [
                h
                for h in ui.children(hwnd)
                if ui.cls(h) == "GfxViewClass"
                and ui.visible(h)
                and ui.bounds(h)[2] > 200
            ]
            view_size = ui.bounds(viewport)[2:]
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline:
                horizontal = []
                for item in ui.children(hwnd):
                    if ui.cls(item).casefold() != "scrollbar" or not ui.visible(item):
                        continue
                    _, _, width, height = ui.bounds(item)
                    if width > height and position(item).maximum > position(item).minimum:
                        horizontal.append(item)
                if len(horizontal) == 1:
                    bar = horizontal[0]
                    break
                time.sleep(0.1)
            else:
                report["scrollbarControls"] = [
                    [ui.control_id(item), bool(ui.visible(item)), ui.bounds(item)]
                    for item in ui.children(hwnd) if ui.cls(item).casefold() == "scrollbar"
                ]
                raise RuntimeError(f"Expected one horizontal Terrain scrollbar, found {len(horizontal)}")
            data = position(bar)
            origin = data.pos
            far = min(origin + 10, data.maximum - max(0, data.page - 1))
            if far == origin:
                far = max(data.minimum, origin - 10)
            if far == origin:
                raise ValueError("No scrollable Terrain viewport")
            from PIL import Image, ImageChops
            before = directory / "origin.png"
            shifted = directory / "shifted.png"
            shutil.copyfile(editor.execute(document, backend, "terrain"), before)
            if move(bar, far) != far:
                raise RuntimeError("Camera scrollbar did not accept the requested position")
            shutil.copyfile(editor.execute(document, backend, "terrain"), shifted)
            with Image.open(before) as first, Image.open(shifted) as second:
                if first.size != second.size or not ImageChops.difference(
                    first.convert("RGB"), second.convert("RGB")
                ).getbbox():
                    raise RuntimeError("Could not verify a changed Terrain viewport")
            if move(bar, origin) != origin:
                raise RuntimeError("Camera scrollbar did not return to its starting position")
            for number in (1, 2):
                competing = process_load(editor.receipt["pid"])
                start = qpc(counter)
                seen = []
                for step in range(60):
                    fraction = 1 - abs(step % 20 - 10) / 10
                    target = round(origin + (far - origin) * fraction)
                    seen.append(move(bar, target))
                    if seen[-1] != target:
                        raise RuntimeError(
                            f"Native scroll expected {target}, got {seen[-1]}"
                        )
                    time.sleep(
                        max(0, (start + (step + 1) * freq / 2 - qpc(counter)) / freq)
                    )
                end = qpc(counter)
                move(bar, origin)
                if len(set(seen)) < 2:
                    raise ValueError("Camera position did not change")
                ticks = []
                for log in editor.session.rglob("*.frames"):
                    for line in log.read_bytes().split(b"\n")[:-1]:
                        t, win, root = map(int, line.split(b","))
                        if win == viewport and root == hwnd and start <= t <= min(end, start + 30 * freq):
                            ticks.append(t)
                stats = summarize(ticks, freq)
                if (ticks[-1] - ticks[0]) / freq < 29:
                    raise RuntimeError("Incomplete frame stream")
                stats.update(
                    passNumber=number,
                    elapsedSeconds=(end - start) / freq,
                    positions=seen,
                    startTick=start,endTick=end,viewport=viewport,root=hwnd,frequency=freq,
                    firstTick=ticks[0],lastTick=ticks[-1],
                    viewportSize=ui.bounds(viewport)[2:],
                )
                if stats["viewportSize"] != view_size or ui.pid_of(viewport)!=editor.receipt["pid"] or ui.ancestor(viewport,2)!=hwnd:
                    raise RuntimeError("Viewport changed during motion")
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
            (directory / "result.json").write_text(json.dumps(report, indent=2), "utf8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("map", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--backend", choices=("legacy", "vulkan"), default="vulkan")
    args = parser.parse_args()
    run(args.map.resolve(strict=True), args.backend, args.out)
