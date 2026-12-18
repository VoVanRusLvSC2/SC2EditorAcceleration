"""Paired CPU-only trials for logging and observation on a self-owned Win32 tree."""

import argparse
import json
import os
import subprocess as sp
from contextlib import ExitStack, nullcontext
from pathlib import Path
from statistics import median
from uuid import uuid4

import win32process as process

from bench_primary_v10 import other_work
from bench_v11_events import LAB, ROOT, isolated
from bench_visible import digest
from v11_profile import CAPACITY, Page
from v11_series import enforce, exclusive, read, stamp

NAMES = ("stock", "empty", "base", "normal", "sync", "buffer", "detail", "overflow")
FIELDS = ("index", "start", "before", "after", "visible", "choice", "end", "cycles")


def invoke(name, mode, n, flags, rounds, stem="trace11", *, switches=None):
    exe = ROOT / ".work" / (stem + ".exe")
    enforce(
        stem in ("trace11", "trace10", "trace9", "create11", "local11") and exe.is_file(),
        "Compile the lab executable",
    )
    enforce(name.startswith("SC2V11-Lab-") and mode in NAMES, "Private run required")
    with ExitStack() as stack:
        env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
        env["SC2_ACCEL_CATALOG"] = "1"
        if switches:
            allowed = {"SC2_V11_TREE_BATCH", "SC2_V11_LABELS", "SC2_V11_UI", "SC2_V11_TRIGGERS"}
            enforce(
                stem == "local11"
                and switches.keys() <= allowed
                and all(v in ("0", "1") for v in switches.values()),
                "Invalid experimental flags",
            )
            env.update(switches)
        file = LAB / (uuid4().hex + ".log")
        if mode == "sync":
            file.parent.mkdir(exist_ok=True, parents=True)
            env["SC2_CATALOG_LOG"] = str(file)
        page = None
        if mode in ("buffer", "detail", "overflow"):
            page = stack.enter_context(Page())
            env.update(
                SC2_V11_PROFILE=page.name, SC2_V11_PROFILE_DETAIL="1" if mode == "detail" else "0"
            )
        args = [str(exe), name, str(NAMES.index(mode)), str(n), str(flags), str(rounds)]
        # Python's subprocess.STARTUPINFO does not carry lpDesktop on Windows.
        # Invoke CreateProcess with win32process and a private temporary output handle.
        result = run_child(args, env, name)
        header, *body = result.splitlines()
        pid, tid, hz, connected = map(int, header.split(","))
        enforce(bool(page) == bool(connected) and len(body) == rounds, "Recorder or count mismatch")
        rows = [dict(zip(FIELDS, map(int, s.split(",")), strict=True)) for s in body]
        enforce(
            all(
                r["index"] == i
                and r["start"] < r["before"] < r["after"] < r["visible"] < r["choice"] < r["end"]
                and r["cycles"]
                for i, r in enumerate(rows)
            ),
            "Bad timestamps",
        )
        data = dict(mode=mode, n=n, flags=flags, hz=hz, rows=rows)
        if page:
            origin = rows[0]["start"] * 10**9 // hz
            info = page.snapshot(pid, tid, origin)
            enforce(
                info["frequency"] == hz and info["counts"]["extension-ready"] == 1,
                "Missing registration",
            )
            if mode == "overflow":
                enforce(
                    info["records"] == CAPACITY and info["dropped"] > 0, "Overflow not reported"
                )
            else:
                enforce(not info["dropped"], "Unexpected overflow")
            if mode == "detail":
                b = info["buckets"]
                enforce(
                    b["first_tree"]["calls"] == rounds
                    and b.get("repeat_tree", {}).get("calls", 0) == rounds * (n - 1),
                    "Insertion accounting mismatch",
                )
                enforce(info["counts"].get("tree-destroy", 0) == rounds, "Missing destruction")
                enforce(not b.get("external_count"), "External count query on passive route")
            else:
                enforce(not info["calls"], "Full profiling active on light path")
            if mode != "overflow":
                data["profile"] = info
            else:
                data["overflow"] = {k: info[k] for k in ("records", "dropped", "capacity")}
        if mode == "sync":
            data["records"] = len(file.read_text("utf8").splitlines())
            enforce(data["records"] >= 1, "No legacy events")
        return data


def run_child(args, env, name, *, timeout_ms=90000, monitor=None):
    import msvcrt
    import tempfile

    import win32event
    import win32job as jobs

    from bench_primary_v10 import prepare_job

    si = process.STARTUPINFO()
    si.lpDesktop = "WinSta0\\" + name
    job = prepare_job()
    handle = None
    LAB.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryFile(dir=LAB) as output, open(os.devnull, "rb") as source:
        si.dwFlags = sp.STARTF_USESTDHANDLES
        si.hStdOutput = si.hStdError = msvcrt.get_osfhandle(output.fileno())
        si.hStdInput = msvcrt.get_osfhandle(source.fileno())
        try:
            os.set_inheritable(output.fileno(), True)
            os.set_inheritable(source.fileno(), True)
            handle, thread, pid, tid = process.CreateProcess(
                args[0],
                sp.list2cmdline(args),
                None,
                None,
                True,
                sp.CREATE_NO_WINDOW | process.CREATE_SUSPENDED,
                env,
                str(LAB),
                si,
            )
            try:
                try:
                    jobs.AssignProcessToJobObject(job, handle)
                except Exception:
                    process.TerminateProcess(handle, 1)
                    raise
                with monitor(handle, thread) if monitor else nullcontext():
                    process.ResumeThread(thread)
                    enforce(win32event.WaitForSingleObject(handle, timeout_ms) == 0, "Test timeout")
            finally:
                thread.Close()
            output.seek(0)
            result = output.read().decode("utf8", "replace")
            code = process.GetExitCodeProcess(handle)
            enforce(code == 0, "Private process failed %s %s" % (code, result[-240:]))
            enforce(result.startswith(f"{pid},{tid},"), "Unexpected result source")
            return result
        finally:
            job.Close()
            if handle:
                handle.Close()


def metrics(r):
    hz = r["hz"]
    rows = r["rows"]
    seq = {}
    for key, a, b in [
        ("choice", "choice", "start"),
        ("fill", "after", "before"),
        ("show", "visible", "after"),
        ("total", "end", "start"),
    ]:
        seq[key] = [(i[a] - i[b]) * 1000 / hz for i in rows]
    seq["cycles"] = [i["cycles"] for i in rows]
    return seq


def percentile(seq):
    return sorted(seq)[(95 * len(seq) + 99) // 100 - 1]


def analyze(folder):
    meta = read(folder / "meta.json")
    pairs = [json.loads(line) for line in (folder / "pairs.jsonl").read_text("utf8").splitlines()]
    enforce(len(pairs) == meta["pairs"], "Interrupted comparison")
    result = []
    for i, pair in enumerate(pairs):
        enforce(i == pair["pair"] and pair["order"] == order(meta["modes"], i), "Unexpected order")
        for mode in pair["order"]:
            r = pair["arms"][mode]
            enforce(
                r["mode"] == mode
                and r["n"] == meta["n"]
                and r["flags"] == meta["flags"]
                and len(r["rows"]) == meta["rounds"],
                "Arm mismatch",
            )
    for a, b in (
        ("stock", "empty"),
        ("empty", "normal"),
        ("base", "normal"),
        ("stock", "normal"),
        ("normal", "sync"),
        ("normal", "buffer"),
        ("sync", "buffer"),
        ("buffer", "detail"),
    ):
        if a not in meta["modes"] or b not in meta["modes"]:
            continue
        for key in metrics(pairs[0]["arms"][a]):
            for first in (True, False):
                if not first and meta["rounds"] == 1:
                    continue
                arms = []
                for mode in (a, b):
                    seq = [metrics(r["arms"][mode])[key] for r in pairs]
                    seq = [r[:1] if first else r[1:] for r in seq]
                    medians = [median(r) for r in seq]
                    values = [val for row in seq for val in row]
                    arms.append(
                        dict(
                            median=median(medians),
                            p95=percentile(values),
                            max=max(values),
                            n=len(values),
                            process=medians,
                        )
                    )
                diffs = [v - u for u, v in zip(arms[0]["process"], arms[1]["process"])]
                result.append(
                    dict(
                        control=a,
                        candidate=b,
                        metric=key,
                        first=first,
                        a=arms[0],
                        b=arms[1],
                        delta=median(diffs),
                        wins=sum(d < 0 for d in diffs),
                        pairs=len(pairs),
                        busy=sum(bool(r["busy"]) for r in pairs),
                    )
                )
    return result


def order(modes, i):
    # Reverse the same rotation on the next trial to balance every pair.
    j = (i // 2) % len(modes)
    base = modes[j:] + modes[:j]
    return base[::-1] if i & 1 else base


def measure(options):
    path = options.folder
    path.mkdir(parents=True, exist_ok=False)
    sources = (
        "catalog_controls.h",
        "catalog_diagnostics.h",
        "bench_v11_trace.cpp",
        "bench_v11_trace.py",
        "v11_profile.py",
        ".work/trace11.exe",
    )
    meta = dict(
        start=stamp(),
        modes=list(NAMES[:-1]),
        n=options.n,
        pairs=options.pairs,
        flags=options.flags,
        rounds=options.rounds,
        hashes={k: digest(ROOT / k) for k in sources},
    )
    exclusive(path / "meta.json", meta)
    with (
        isolated() as (desk, name),
        (path / "pairs.jsonl").open("x", encoding="utf8", newline="\n") as out,
    ):
        overflow = invoke(name, "overflow", 8, 0, 1)
        exclusive(path / "capacity.json", overflow)
        for i in range(meta["pairs"]):
            sequence = order(meta["modes"], i)
            arms = {}
            busy = set(other_work())
            for mode in sequence:
                arms[mode] = invoke(name, mode, meta["n"], meta["flags"], meta["rounds"])
                busy.update(other_work())
            print(
                json.dumps(
                    dict(pair=i, order=sequence, arms=arms, busy=sorted(busy)),
                    separators=(",", ":"),
                ),
                file=out,
                flush=True,
            )
            print(stamp(), i + 1, sorted(busy), flush=True)
    exclusive(path / "summary.json", analyze(path))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--check", action="store_true")
    p.add_argument("--pairs", type=int, default=8)
    p.add_argument("--rounds", type=int, default=16)
    p.add_argument("--n", type=int, default=500)
    p.add_argument("--flags", type=int, default=0)
    args = p.parse_args()
    if args.check:
        enforce(analyze(args.folder) == read(args.folder / "summary.json"), "Statistics mismatch")
        print("Verified", args.folder.name)
    else:
        enforce(
            1 <= args.pairs <= 100
            and 1 <= args.rounds <= 400
            and 0 <= args.flags <= 31
            and 1 <= args.n <= 50000,
            "Invalid parameters",
        )
        measure(args)
