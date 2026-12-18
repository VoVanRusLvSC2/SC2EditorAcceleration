"""Cold UI/Triggers opening through a verified selection in our Win32 fixture only."""

import argparse
import importlib.util
import json
import os
import site
import subprocess as sp
import sys
import time
from pathlib import Path
from statistics import median

if __name__ == "__main__" and sys.flags.isolated:
    project = Path(__file__).resolve().parent
    sys.path.insert(0, str(project))
    site.addsitedir(str(project / ".venv/Lib/site-packages"))

import modules as win
from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import percentile, run_child
from bench_visible import desktop_name, digest
from v11_metrics import Counters, delta, process_times, times
from v11_series import enforce, exclusive, read, stamp
from v11_watch import identity

ARMS = {
    "stock": ("path10", {}),
    "v9": ("path9", {}),
    "v10": ("path10", {}),
    "local": ("path11", {}),
    "native": ("path11", {"SC2_V11_NATIVE_PATH": "1"}),
    "no-label": ("path11", {"SC2_V11_LABELS": "0"}),
    "off": ("path11", {"SC2_V11_UI": "0", "SC2_V11_TRIGGERS": "0"}),
}
for name, use_active, native, held in [
    ("forward", False, True, True),
    ("active", True, True, True),
    ("active-plain", True, True, False),
    ("active-msaa", True, False, True),
]:
    options = {
        "SC2_V11_TREE_FORWARD": "1",
        "SC2_V11_REQUIRE_FORWARD": "1",
        "SC2_V11_WAIT_ROWS": "1",
        "SC2_V11_NATIVE_PATH": str(int(native)),
        "SC2_V11_TREE_BATCH": str(int(held)),
        "SC2_V11_TREE_ACTIVE": str(int(use_active)),
    }
    if held:
        options["SC2_V11_REQUIRE_BATCH"] = "1"
    if use_active:
        options["SC2_V11_REQUIRE_ACTIVE"] = "1"
    ARMS[name] = ("path11", options)
RESOURCES = ("private", "peak", "handles", "gdi", "user")
START = (
    "pid",
    "tid",
    "frame",
    "tree",
    "hz",
    "groups",
    "initial",
    "start",
    "before",
    "after",
    "shown",
    "choice",
    "cycles",
)
END = (
    "attached",
    "literal",
    "certified",
    "notices",
    "selected",
    "stop",
    "end",
    "useCycles",
    "closeCycles",
)
REFERENCE = ROOT.parent / ".work/v11/control"
clock = time.perf_counter_ns


def load_picker(arm):
    source = (REFERENCE if arm in ("stock", "v9", "v10") else ROOT) / "picker_windows.py"
    spec = importlib.util.spec_from_file_location("ui_trial", source)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def child(args):
    desk = args.child
    tid = win.kernel.GetCurrentThreadId()
    enforce(
        sys.flags.isolated
        and desk.startswith("SC2V11-Lab-")
        and desktop_name(win.thread_desk(tid)) == desk,
        "Private controller required",
    )
    print(f"{os.getpid()},{tid},test", flush=True)
    label = args.arm
    executable, options = ARMS[label]
    ui = load_picker(label)
    n, depth, width, flags, events = args.n, args.depth, args.width, args.flags, args.events
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env["SC2_ACCEL_CATALOG"] = "1"
    env.update(options)
    os.environ.update(options)
    navigation = label not in ("stock", "off")
    rows = []
    exe = ROOT / ".work" / (executable + ".exe")
    cmd = [str(exe), desk, str(n), str(depth), str(width), str(flags), str(int(label != "stock"))]
    with sp.Popen(
        cmd, env=env, stdin=sp.DEVNULL, stdout=sp.PIPE, creationflags=sp.CREATE_NO_WINDOW
    ) as p:
        try:
            values = p.stdout.readline()
            first = dict(zip(START + RESOURCES, map(int, values.split()), strict=True))
            frame = first.pop("frame")
            h = first.pop("tree")
            pid, owner = first.pop("pid"), first.pop("tid")
            enforce(pid == p.pid and first["groups"] == n // (depth + width), "Process identity")

            def verify():
                enforce(
                    p.poll() is None
                    and identity(h) == (owner, pid)
                    and identity(frame) == (owner, pid)
                    and ui.ancestor(h, 2) == frame
                    and ui.visible(h)
                    and ui.enabled(h)
                    and ui.control_id(h) == (28 if flags & 8 else 18),
                    "Synthetic control changed",
                )

            verify()
            created = times(process_times, int(p._handle))[0]
            with Counters(p._handle, p.pid, created, owner) as counters:
                before = counters.sample(0)
                generation = 0
                if navigation:
                    for i in range(events):
                        counter = i % 2 if args.route == "hot" else i
                        section = (counter * 37) % first["groups"]
                        index = (counter * 29 + 1) % width
                        parts = (
                            f"Раздел {section}",
                            *(f"Уровень {j}" for j in range(1, depth)),
                            f"Объект {index}",
                        )
                        expected = section * (depth + width) + depth + index + 1
                        verify()
                        wall = clock()
                        node = ui.navigate_module(
                            p.pid, frame, "Offline.SC2Map", parts, lambda: False
                        )
                        duration = clock() - wall
                        enforce(
                            node and ui.tree_message(frame, 0x8000 + 10) == expected,
                            "Wrong dependent value after navigation",
                        )
                        rows.append(duration)
                        generation = expected
                        if not i:
                            cold = counters.sample(0)
                else:
                    cold = counters.sample(0)
                    enforce(ui.tree_message(frame, 0x8000 + 10) == 1, "No first selection")
                end = counters.sample(0)
            verify()
            enforce(ui.post(frame, 0x10, 0, 0), "Fixture refused close")
            output, _ = p.communicate(timeout=10)
            enforce(p.returncode == 0, "Host failed")
            last = dict(zip(END + RESOURCES, map(int, output.split()), strict=True))
            enforce(last["selected"] == (generation or 1), "Final selection changed")
        finally:
            if p.poll() is None:
                p.terminate()
                p.wait(timeout=5)
    print(
        json.dumps(
            dict(
                label=label,
                first=first,
                last=last,
                times=rows,
                firstCost=delta(before, cold),
                totalCost=delta(before, end),
                private=end["private"],
                peak=end["peak_rss"],
            ),
            separators=(",", ":"),
        ),
        flush=True,
    )


def invoke(name, arm, args):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    command = [
        sys._base_executable,
        "-I",
        "-B",
        "-X",
        "utf8",
        str(Path(__file__).resolve()),
        "--child",
        name,
        "--arm",
        arm,
        "--n",
        str(args.n),
        "--depth",
        str(args.depth),
        "--width",
        str(args.width),
        "--flags",
        str(args.flags),
        "--events",
        str(args.events),
        "--route",
        args.route,
    ]
    output = run_child(command, env, name)
    row = json.loads(output.strip().splitlines()[-1])
    enforce(row["label"] == arm, "Invalid host")
    return row


def metrics(row, meta):
    arm = row["label"]
    first, last, seq = row["first"], row["last"], row["times"]
    hz = first["hz"]
    n = meta["n"]
    enforce(
        hz > 0
        and first["groups"] == n // (meta["depth"] + meta["width"])
        and first["start"]
        < first["before"]
        < first["after"]
        < first["shown"]
        < first["choice"]
        < last["stop"]
        < last["end"],
        "Invalid boundaries",
    )
    nav = arm not in ("stock", "off")
    enforce(
        len(seq) == (meta["events"] if nav else 0) and all(t > 0 for t in seq),
        "Invalid navigation count",
    )
    enforce(bool(last["attached"]) == nav and last["notices"] >= 1, "Not attached")
    if arm != "v9":
        enforce(not first["initial"], "Observer changed opening")
    if ARMS[arm][1].get("SC2_V11_NATIVE_PATH") == "1":
        enforce(bool(last["certified"]) == bool(not (meta["flags"] & 2)), "Wrong verification path")
    data = dict(
        cycles=first["cycles"],
        private=row["private"],
        peak=row["peak"],
        gdi=last["gdi"],
        user=last["user"],
        handles=last["handles"],
    )
    for key, a, b in [
        ("create", "start", "before"),
        ("fill", "before", "after"),
        ("show", "after", "shown"),
        ("initial", "shown", "choice"),
        ("choice", "start", "choice"),
    ]:
        data[key] = (first[b] - first[a]) * 1000 / hz
    data["close"] = (last["end"] - last["stop"]) * 1000 / hz
    if seq:
        data.update(
            cold=seq[0] / 1e6,
            combined=data["choice"] + seq[0] / 1e6,
            first_cycles=row["firstCost"]["ui_cycles"],
            all_cycles=row["totalCost"]["ui_cycles"],
        )
        if len(seq) > 1:
            data.update(
                repeat=median(seq[1:]) / 1e6,
                p95=percentile(seq[1:]) / 1e6,
                longest=max(seq[1:]) / 1e6,
            )
    return data


def order(group, arms):
    offset = (group // 2) % len(arms)
    seq = arms[offset:] + arms[:offset]
    return list(reversed(seq)) if group % 2 else list(seq)


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms = meta["arms"]
    enforce(len(rows) == meta["groups"] * len(arms), "Incomplete data")
    values = {k: [] for k in arms}
    for i, row in enumerate(rows):
        group, j = divmod(i, len(arms))
        k = order(group, arms)[j]
        enforce(row["label"] == k and row["group"] == group, "Unexpected order")
        values[k].append(metrics(row, meta))

    def stats(x):
        return dict(n=len(x), median=median(x), p95=percentile(x), max=max(x))

    by = {
        arm: {key: stats([x[key] for x in entries]) for key in entries[0]}
        for arm, entries in values.items()
    }
    paired = {}
    for a in arms:
        for b in arms:
            if a == b:
                continue
            checks = {}
            for key in sorted(set(by[a]) & set(by[b])):
                diff = [
                    right[key] - left[key] for left, right in zip(values[a], values[b], strict=True)
                ]
                checks[key] = dict(
                    change=median(diff),
                    wins=sum(d < 0 for d in diff),
                    losses=sum(d > 0 for d in diff),
                )
            paired[a + "-" + b] = checks
    return dict(busy=sum(bool(r["busy"]) for r in rows), values=values, stats=by, pairs=paired)


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Invalid summary")
        print("Verified", folder.name)
        return
    arms = args.arms
    enforce(
        1 <= args.groups <= 48
        and 1 <= args.events <= 512
        and 8 <= args.n <= 50000
        and args.width + args.depth <= args.n
        and 1 <= args.depth <= 32
        and 3 <= args.width <= 4096
        and 0 <= args.flags < 64
        and len(set(arms)) == len(arms) >= 2,
        "Bounds",
    )
    sources = (
        "bench_v11_paths.py",
        "bench_v11_path_host.cpp",
        "bench_v11_path_local.cpp",
        "bench_v11_path_nine.cpp",
        "catalog_controls.h",
        "catalog_lookup.h",
        "catalog_dispatch.h",
        "catalog_active.h",
        "catalog_forward.h",
        "catalog_batch.h",
        "picker_windows.py",
    )
    hashes = {k: digest(ROOT / k) for k in sources}
    hashes["reference_picker"] = digest(REFERENCE / "picker_windows.py")
    for arm in arms:
        stem = ARMS[arm][0] + ".exe"
        hashes[stem] = digest(ROOT / ".work" / stem)
    folder.mkdir(exist_ok=False, parents=True)
    meta = dict(
        start=stamp(),
        groups=args.groups,
        n=args.n,
        events=args.events,
        depth=args.depth,
        width=args.width,
        flags=args.flags,
        arms=arms,
        route=args.route,
        hashes=hashes,
    )
    exclusive(folder / "meta.json", meta)
    with (
        isolated() as (_, name),
        (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out,
    ):
        for i in range(args.groups):
            for arm in order(i, arms):
                busy = other_work()
                row = invoke(name, arm, args)
                result = metrics(row, meta)
                row.update(group=i, end=stamp(), busy=sorted(set(busy + other_work())))
                print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
                print(
                    stamp(),
                    i,
                    arm,
                    round(result["choice"], 2),
                    round(result.get("cold", 0), 2),
                    flush=True,
                )
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", nargs="?", type=Path)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--n", type=int, default=5000)
    p.add_argument("--events", type=int, default=101)
    p.add_argument("--width", type=int, default=46)
    p.add_argument("--depth", type=int, default=4)
    p.add_argument("--flags", type=int, default=0)
    p.add_argument("--child")
    p.add_argument("--arm", choices=ARMS)
    p.add_argument("--route", choices=("hot", "spread"), default="spread")
    p.add_argument("--arms", nargs="+", choices=ARMS, default=["stock", "v10", "local", "native"])
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    if args.child:
        child(args)
    elif args.folder:
        run(args)
    else:
        p.error("Missing folder")
