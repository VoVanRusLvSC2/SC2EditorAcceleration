"""Read-only admission checks for the supervised V11 series. This program never starts an editor."""

import argparse
import hashlib
import sys
import time
from pathlib import Path

import bench_primary_v10 as base
from v11_series import Series, enforce, read, stamp, update
from v11_session_stats import busy_percent, power, system_sample

ROOT = Path(__file__).resolve().parent
LAB = ROOT / ".work/v11-live"
ORIGINAL = ROOT.parent / ".work/fixtures/DustlineJunction.SC2Map"
V10 = ROOT.parent / ".work/v11/control"
RELEASE = ROOT
MONITOR = LAB / "quiet.json"
SERIES = Series(LAB)
FILES = ("SC2 Editor Acceleration.exe", "bin/SC2EditorCatalog.dll", "bin/SC2EditorAccelerator.dll")
WATCH = (
    "bench_primary_v11.py",
    "bench_primary_v10.py",
    "bench_visible.py",
    "v11_clock.py",
    "v11_profile.py",
    "v11_session_stats.py",
    "v11_preflight.py",
    "v11_series.py",
    "v11_primary_step.py",
    "v11_watch.py",
    "v11_metrics.py",
    "v11_readiness.py",
    "modules.py",
    "counters.py",
    "direct_open.py",
    "launch_evidence.py",
)
PRODUCTION = (
    "catalog_launch.py",
    "direct_open.py",
    "editor_start.py",
    "model_picker.py",
    "picker_windows.py",
    "opening_burst.py",
    "core.py",
    "native.py",
    "launch_cache.py",
    "modules.py",
    "workload.py",
    "project_paths.py",
    "document_index.py",
    "model_catalog.py",
    "warm_windows.py",
)
QUIET_S = 120


def digest_set(root, files, expected=None):
    state = hashlib.sha256()
    for name in sorted(files):
        h = base.digest(root / name)
        if expected is not None:
            enforce(h == expected[name], "Changed reference file: " + name)
        state.update((name + " " + h + "\n").encode("utf8"))
    return state.hexdigest()


def identity(variant):
    enforce(sys.version_info[:2] == (3, 13) and sys.maxsize > 2**32, "Expected 64-bit Python 3.13")
    interpreter = Path(sys.executable).with_name("pythonw.exe")
    runtime = Path(sys.base_prefix) / "python313.dll"
    frozen = read(ROOT / "evidence-v11/baseline.json")
    original = base.digest(ORIGINAL)
    editor = base.digest(base.EXE)
    enforce(original == frozen["fixtures"][ORIGINAL.name], "Unexpected source map")
    enforce(
        editor == base.SUPPORTED == read(ROOT / "evidence-v11/desktop-baseline.json")["editorSHA"],
        "Unsupported editor",
    )
    result = dict(
        fixture="DustlineJunction",
        mapSHA=original,
        editorSHA=editor,
        protocolSHA=digest_set(ROOT, WATCH),
        interpreterSHA=base.digest(interpreter),
        pythonVersion=sys.version.split()[0],
        runtimeSHA=base.digest(runtime),
        originMode="direct-Text-fresh-cache-py313-"
        + base.digest(runtime)
        + "-"
        + base.digest(interpreter),
        editorVersion=base.version(base.EXE),
    )
    if variant == "stock":
        return result
    enforce(variant in ("V10", "V11", "V11-control"), "Invalid series variant")
    build = V10 if variant == "V10" else RELEASE
    expected = read(ROOT / "evidence-v11/baseline-sources.json") if build == V10 else None
    result.update(sourcesSHA=digest_set(build, PRODUCTION, expected))
    for key, name in zip(("launcherSHA", "catalogSHA", "helperSHA"), FILES):
        item = build / name
        h = base.digest(item)
        if build == V10:
            enforce(h == frozen["release"]["10"]["binaries"][name], "V10 binary mismatch")
        result[key] = h
        enforce(
            base.version(item) == ("10.0.0.0" if build == V10 else "11.0.0.0"),
            "Unexpected file version: " + name,
        )
    return result


def display(series=SERIES):
    try:
        base.system_ok(series.monitor_span())
    except BaseException:
        series.stop("System event or unavailable display history")
        raise


def quiet_ready(state, utc, mono):
    if state.get("blocked") or state.get("last") is None:
        return False
    last = state["last"]
    return (
        0 <= mono - last["mono"] <= 12
        and 0 <= utc - last["unix"] <= 12
        and min(last["mono"] - state["begin"]["mono"], last["unix"] - state["begin"]["unix"])
        >= QUIET_S
    )


def advance(state, blocked, utc, mono):
    last = state.get("last")
    tick = dict(mono=mono, unix=utc)
    if (
        not last
        or state.get("blocked")
        or blocked
        or not (0 <= mono - last["mono"] <= 6 and 0 <= utc - last["unix"] <= 6)
    ):
        state["begin"] = tick
    state.update(last=tick, blocked=sorted(blocked))
    return state


def watch(seconds):
    SERIES.prior()
    display()
    state = {}
    origin = time.monotonic()
    next_check = origin + 10
    last_state = None
    a = system_sample()
    while True:
        t = time.monotonic()
        if t >= next_check:
            display()
            next_check = t + 10
        active = base.other_work()
        try:
            base.interactive()
        except (RuntimeError, OSError):
            active.append("locked")
        advance(state, active, time.time(), time.monotonic())
        state["system_busy_pct"] = busy_percent(a, system_sample())
        state["power"] = power()
        update(MONITOR, state)
        ready = quiet_ready(state, time.time(), time.monotonic())
        key = (tuple(active), ready)
        if key != last_state:
            print(stamp(), active, "clear" if ready else "not admitted", flush=True)
            last_state = key
        if t - origin >= seconds:
            break
        time.sleep(2)


def eligible(variant, *, launch=False):
    display()
    build = identity(variant)
    next_index = SERIES.next(variant, build)
    desk = base.interactive()
    base.preflight()
    if launch:
        enforce(
            MONITOR.is_file() and quiet_ready(read(MONITOR), time.time(), time.monotonic()),
            "No recent quiet interval",
        )
    return build, next_index, desk


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--watch", type=int, default=0)
    args = p.parse_args()
    if not 0 <= args.watch <= 3600:
        p.error("Watch for up to one hour")
    if args.watch:
        watch(args.watch)
    else:
        display()
        print("Prior records", len(SERIES.prior()), "in use", base.other_work(), "power", power())
