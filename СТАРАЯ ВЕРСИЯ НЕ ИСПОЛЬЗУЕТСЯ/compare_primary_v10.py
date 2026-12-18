"""Compare stock and V10, then the primary and isolated desktops. This script never opens the Editor."""

import argparse
import hashlib
import json
import math
from datetime import datetime
from pathlib import Path
from statistics import median

ROOT = Path(__file__).resolve().parent
MODULES = ("Text", "UI", "Triggers", "Data")
ROUTE = MODULES * 6 + ("Text",)


def require(ok, message):
    if not ok:
        raise ValueError(message)


# Source for the published measurements is in commit 4194ea4.
RECORDED_OBSERVER = "e426f427a35527d4913393a6be03cde35bc956c5a8c46b85929ad69e12e5d95b"


def verify_run(run, variant, desktop="Default", *, partial=False):
    require(
        run["variant"] == variant and run["desktop"] == desktop and run["desktopVerified"],
        "Wrong variant or desktop",
    )
    require(run["identityVerified"] and run["expectedDLLs"], "Process or DLL check failed")
    if partial:
        require(
            variant == "V10"
            and run["excluded"]
            and not run["clean"]
            and run["error"] == "(1400, 'GetClassName', 'Invalid window handle.')",
            "Not the interrupted observer run",
        )
        require(
            len(run["steps"]) == 2 and run["harnessSHA"] == RECORDED_OBSERVER,
            "Unexpected diagnostic run",
        )
    else:
        require(run.get("normalExit") and run["clean"] and "error" not in run, "Unclean run")
        require(4 <= len(run["steps"]) <= len(ROUTE), "Insufficient or unexpected steps")
        require(len(run["steps"]) == len(ROUTE) or run.get("switchIncomplete"), "Truncated run")
    require(run["originalsOK"] and run["copyOK"], "Document hash mismatch")
    require(0 < run["duration"] < 180, "Time budget exceeded")
    require(all(x.get("cleared", math.inf) - x["at"] < 5.5 for x in run["busy"]), "Stall")
    last = 0
    for target, step in zip(ROUTE, run["steps"]):
        require(step["module"] == target, "Wrong module order")
        start = step["at"] - step["seconds"]
        require(start >= last - 1e-6 and 0 <= step["caption"] <= step["seconds"], "Invalid timing")
        require(step["at"] < step["confirmedAt"] < run["duration"], "No confirmed response")
        last = step["confirmedAt"]
    require(run["steps"][0]["at"] == run["steps"][0]["seconds"], "Missing launcher overhead")
    if partial:
        receipt = run["receipt"]
        require(receipt["catalog"].get("extension-ready") == 1, "Missing DLL receipt")
        events = receipt["events"]
        require(
            any(
                e.get("sha256") == run["editorSHA"] and e["event"] == "editor-identity"
                for e in events
            ),
            "Missing editor SHA",
        )
        require(
            any(e["event"] == "compatibility" and e["reason"] == "compatible" for e in events)
            and any(e["event"] == "hook-registered" and e["code"] == 0 for e in events),
            "Observer not verified",
        )
        return
    require(all(run["evidence"][m]["launchVerified"] for m in MODULES), "Invalid launch")
    if variant == "stock":
        require(not run["catalog"], "Unexpected extension activity")
    else:
        require(run["evidence"]["Text"]["observerVerified"], "Unverified V10 observer")


def compare(before, after, *, desktops=False, partial=False):
    require(not (desktops and partial), "A partial trial cannot establish a desktop comparison")
    if desktops:
        verify_run(before, "V10")
        verify_run(after, "V10", "Private")
        for field in ("launcherSHA", "catalogSHA", "helperSHA"):
            require(before[field] == after[field], "Different binaries")
    else:
        verify_run(before, "stock")
        verify_run(after, "V10", partial=partial)
    require(before["harnessSHA"] == after["harnessSHA"], "Mismatched harnessSHA")
    for k in ("map", "mapSHA", "editorSHA", "editor"):
        require(before[k] == after[k], "Mismatched " + k)
    pause = datetime.fromisoformat(after["startUTC"]).timestamp() - before["endUnix"]
    require(pause >= 600, "Cooling interval too short")
    count = min(len(before["steps"]), len(after["steps"]))
    rows = []

    def add(operation, a, b, n=1):
        require(a > 0 and b > 0, "Invalid result")
        rows.append(
            dict(
                operation=operation,
                n=n,
                before_ms=1000 * a,
                after_ms=1000 * b,
                delta_ms=1000 * (b - a),
                saved_pct=100 * (a - b) / a,
            )
        )

    n_first = min(count, 4)
    for i, label in enumerate(("Launch to Text", "UI", "Triggers", "Data")[:n_first]):
        add(label, before["steps"][i]["seconds"], after["steps"][i]["seconds"])
    add(
        "Sum of first two waits" if partial else "Sum of first four waits",
        *(sum(x["seconds"] for x in r["steps"][:n_first]) for r in (before, after)),
    )
    for module in MODULES:
        samples = [
            [s["seconds"] for s in r["steps"][4:count] if s["module"] == module]
            for r in (before, after)
        ]
        if samples[0]:
            add("Return to " + module, median(samples[0]), median(samples[1]), len(samples[0]))
    return dict(
        pause=pause,
        partial=partial,
        overlap=any(run["overlap"] for run in (before, after)),
        rows=rows,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", nargs="?", type=Path, default=ROOT / "evidence-v10" / "primary")
    folder = parser.parse_args().folder
    partial = not (folder / "V10.json").exists()
    stock, v10 = [
        json.loads((folder / (v + ".json")).read_text("utf8"))
        for v in ("stock", "interrupted" if partial else "V10")
    ]
    expected = (
        RECORDED_OBSERVER
        if partial
        else hashlib.sha256((ROOT / "bench_primary_v10.py").read_bytes()).hexdigest()
    )
    require(expected == v10["harnessSHA"], "Different measurement script")
    known = json.loads((ROOT / "evidence-v10/reference-check.json").read_text("utf8"))["10"][
        "binaries"
    ]
    for field, name in (
        ("launcherSHA", "SC2 Editor Acceleration.exe"),
        ("catalogSHA", "bin/SC2EditorCatalog.dll"),
        ("helperSHA", "bin/SC2EditorAccelerator.dll"),
    ):
        require(known[name] == v10[field], "Different " + name)
    print("Default desktop: stock vs V10")
    display(compare(stock, v10, partial=partial))
    if partial:
        stop = json.loads((folder / "stop.json").read_text("utf8"))
        gap = datetime.fromisoformat(stop["observedUTC"]).timestamp() - v10["endUnix"]
        require(
            gap > 0
            and stop["eventId"] == 4101
            and stop["provider"] == "Display"
            and not stop["furtherRuns"],
            "Invalid stop record",
        )
        print(f"Display 4101 occurred {gap:.2f} s after the trial. No private V10 timing.")
        return
    hidden = folder / "private.json"
    if hidden.is_file():
        other = json.loads(hidden.read_text("utf8"))
        print("V10: default vs private desktop")
        if not other["clean"]:
            print("Private trial incomplete, excluded from comparison")
            return
        display(compare(v10, other, desktops=True))


def display(report):
    if report["partial"]:
        print("INCOMPLETE: two confirmed responses only, excluded from full comparisons.")
    if report["overlap"]:
        print("Concurrent game or editor detected. Timings are diagnostic only.")
    print("Seconds between runs:", round(report["pause"], 2))
    print("operation,n_per_process,before_ms,after_ms,after_minus_before_ms,time_saved_pct")
    for row in report["rows"]:
        print(
            "{operation},{n},{before_ms:.3f},{after_ms:.3f},{delta_ms:.3f},{saved_pct:.2f}".format(
                **row
            )
        )


if __name__ == "__main__":
    main()
