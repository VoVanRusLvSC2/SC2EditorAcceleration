"""Read the supported manifest as data and exercise only private standard controls."""

import os
import xml.etree.ElementTree as ET
from argparse import ArgumentParser
from pathlib import Path

import win32api

from bench_primary_v10 import EXE, SUPPORTED, other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

KEYS = "kind mode step visible_style on_screen system_prop paints hidden shown pos_hide pos_show style_changes disabled enabled".split()


def manifest():
    enforce(digest(EXE) == SUPPORTED, "Unsupported editor")
    # Only the RT_MANIFEST resource, never an executable image load.
    lib = win32api.LoadLibraryEx(str(EXE), 0, 0x22)
    try:
        text = win32api.LoadResource(lib, 24, 1)
    finally:
        win32api.FreeLibrary(lib)
    match = [
        x.get("version")
        for x in ET.fromstring(text).iter()
        if x.tag.endswith("assemblyIdentity")
        and x.get("name") == "Microsoft.Windows.Common-Controls"
    ]
    enforce(match == ["6.0.0.0"] and digest(EXE) == SUPPORTED, "Unsupported manifest")
    return match[0]


def summarize(rows):
    enforce(len(rows) == 320, "Incomplete simulation")
    for i, r in enumerate(rows):
        mode = (i // 5) % 32
        enforce(r["mode"] == mode and r["kind"] == i // 160 and r["step"] == i % 5, "Invalid order")
        hide = mode & 2 or (i % 5 >= 2 and mode & 4)
        enforce(bool(r["visible_style"]) != bool(hide), "Visibility changed during redraw")
        if i % 5 == 4:
            enforce(bool(r["on_screen"]) != bool(hide), "Final visibility mismatch")
            enforce(r["enabled"] == 1 and r["disabled"] == 1 + bool(mode & 16), "Lost host message")
    return dict(
        cases=len(rows) // 5,
        observations=len(rows),
        system_flag=sum(r["system_prop"] != 0 for r in rows),
        single=sum(r["disabled"] == 1 for r in rows if r["step"] == 4),
        double=sum(r["disabled"] == 2 for r in rows if r["step"] == 4),
        visible=sum(bool(r["on_screen"]) for r in rows if r["step"] == 4),
        visiblePaint=sum(bool(r["on_screen"] and r["paints"]) for r in rows if r["step"] == 4),
    )


def trial():
    sources = ("bench_v11_redraw.py", "bench_v11_redraw.cpp", ".work/redraw11.exe")
    metadata = dict(
        start=stamp(),
        common=manifest(),
        editorSHA=SUPPORTED,
        busy=other_work(),
        sha={Path(k).name: digest(ROOT / k) for k in sources},
    )
    with isolated() as (_, name):
        raw = run_child([str(ROOT / ".work/redraw11.exe"), name], os.environ.copy(), name)
    rows = [dict(zip(KEYS, map(int, r.split(",")), strict=True)) for r in raw.splitlines()[1:]]
    return dict(**metadata, finish=stamp(), rows=rows, summary=summarize(rows))


if __name__ == "__main__":
    p = ArgumentParser(description=__doc__)
    p.add_argument("file", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    if args.check:
        result = read(args.file)
        enforce(summarize(result["rows"]) == result["summary"], "Statistics mismatch")
    else:
        result = trial()
        exclusive(args.file, result)
    print(result["summary"])
