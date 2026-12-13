"""Recompute the supervised primary-desktop observations from sanitized evidence only."""

import argparse
from pathlib import Path
from statistics import median

from v11_metrics import delta
from v11_series import ROUTE, enforce, exclusive, read
from v11_session_stats import busy_percent

ROOT = Path(__file__).resolve().parent
LAB = ROOT / ".work/v11-live"
PUBLIC = ROOT / "evidence-v11/primary"
SENSITIVE = {
    "pid",
    "tid",
    "hwnd",
    "title_text",
    "filename",
    "caption_text",
    "document_path",
    "location",
    "created_pid",
    "arguments",
    "keys",
    "payload",
    "lp",
    "wp",
    "directory",
    "exe_path",
    "selection_text",
}


def validate_private(data):
    if isinstance(data, dict):
        for k, v in data.items():
            enforce(k.lower() not in SENSITIVE, "Private field: " + k)
            validate_private(v)
    elif isinstance(data, list):
        for v in data:
            validate_private(v)
    elif isinstance(data, str):
        enforce(
            "\\" not in data and "://" not in data and ":/" not in data and len(data) <= 220,
            "Non-portable string",
        )


def release(index):
    r = read(LAB / str(index) / "result.json")
    enforce(index == r["index"] and index in range(1, 5), "Unknown attempt")
    for key in ("closedClock", "closedUnix"):
        r.pop(key)
    r["excluded"] = not r["clean"]
    if r["excluded"]:
        r["reason"] = "Incomplete observation, not included in comparison"
    validate_private(r)
    file = PUBLIC / (
        str(index) + "-" + r["variant"] + ("-partial" if r["excluded"] else "") + ".json"
    )
    if file.exists():
        enforce(read(file) == r, "Changed evidence")
    else:
        exclusive(file, r)
    return file


def aggregate(row):
    d = dict(
        cpu_ms=(row["user_ns"] + row["kernel_ns"]) / 1e6,
        read_bytes=row.get("read_bytes"),
        reads=row.get("read_operations"),
        private_delta=row.get("private"),
    )
    if "ui_kernel_ns" in row:
        d.update(
            ui_cpu_ms=(row["ui_kernel_ns"] + row["ui_user_ns"]) / 1e6,
            ui_cycles=row.get("ui_cycles"),
        )
    return d


def analyze_step(step, r):
    samples = r["counters"]["samples"]
    first = samples[step["firstSample"]]
    reply = samples[step["samples"]["reply"]]
    command = step["command_ns"]
    marks = step["offset_ns"]
    enforce(
        marks["eligible"] <= marks["reply"] and command + marks["reply"] <= reply["at_ns"],
        "Invalid response order",
    )
    enforce(step["confirmed"] == ("confirm" in marks), "Inconsistent confirmation")
    enforce(step["verified"] == (step["useful_ns"] is not None), "Inconsistent readiness")
    e = delta(first["editor"], reply["editor"])
    if step.get("toReply"):
        enforce(e == step["toReply"]["editor"], "Different editor delta")
    info = dict(
        module=step["module"],
        route=step["route"],
        confirmed=step["confirmed"],
        command_s=command / 1e9,
        reply_ms=marks["reply"] / 1e6,
        eligible_ms=marks["eligible"] / 1e6,
        eligible_to_reply_ms=(marks["reply"] - marks["eligible"]) / 1e6,
        confirm_ms=marks["confirm"] / 1e6 if "confirm" in marks else None,
        proven_useful_ms=step["useful_ns"] / 1e6 if step["verified"] else None,
        foreground=step["flags"]["foreground"],
        active=step["flags"]["active"],
        editor=aggregate(e),
        sample_span_ms=e["elapsed_ns"] / 1e6,
        priority_before=first["editor"]["priority"],
        priority_reply=reply["editor"]["priority"],
        private_bytes=reply["editor"]["private"],
        peak_rss=reply["editor"]["peak_rss"],
        machine_cpu_pct=busy_percent(first["machine"], reply["machine"]),
        guard_max_ms=step["proof"].get("max_guard_ns", 0) / 1e6,
    )
    if "helper" in first and "helper" in reply:
        info["helper"] = aggregate(delta(first["helper"], reply["helper"]))
    if step["module"] == "UI" and step["route"] != "return":
        anchor = first["anchor"]
        messages = [
            record
            for record in r.get("catalog_time", [])
            if record["id"] == 18 and record["event"] == "label-start" and record["n"] == 0x1132
        ]
        offsets = [
            (m["tick_ms"] - anchor["tick_ms"]) + (anchor["relative_ns"] - command) / 1e6
            for m in messages
        ]
        between = [d for d in offsets if 0 <= d <= info["reply_ms"]]
        info.update(
            label_start_est_ms=round(between[0]) if len(between) == 1 else None,
            count_probe=any(k["op"] == 0x1105 for k in step["proof"].get("queries", [])),
        )
        if step["proof"].get("caret_verified"):
            proof = step["proof"]
            info.update(
                caret_ms=(proof["caret_check_ns"] - proof["selection_start_ns"]) / 1e6,
                root_at_ms=proof["root_seen_ns"] / 1e6,
                command_to_caret_ms=proof["caret_check_ns"] / 1e6,
            )
    return info


def analyze(path):
    r = read(path)
    validate_private(r)
    enforce(
        r["fixture"] == "DustlineJunction"
        and r["defaultDesktop"]
        and r["pidVerified"]
        and r["librariesVerified"]
        and r["sourceOK"]
        and r["copyOK"]
        and r["inputsOK"]
        and r["driverOK"]
        and not r["concurrent"]
        and r["duration"] < 180,
        "Invalid supervised record",
    )
    enforce(r["excluded"] != r["clean"], "Invalid exclusion")
    if r["clean"]:
        enforce(
            r["normalExit"]
            and not r.get("error")
            and len(r["steps"]) == 9
            and tuple(s["module"] for s in r["steps"]) == ROUTE * 2 + ("Text",)
            and all(s["confirmed"] for s in r["steps"]),
            "Incomplete route",
        )
        if r["variant"] != "stock":
            enforce(
                r["catalog"].get("extension-ready") and r["proof"]["Text"]["observerVerified"],
                "Extension not verified",
            )
    steps = [analyze_step(s, r) for s in r["steps"] if "reply" in s["offset_ns"]]
    repeated = [s["reply_ms"] for s in steps if s["route"] == "return"]
    return dict(
        variant=r["variant"],
        index=r["index"],
        eligible=r["clean"],
        desktop="Default",
        source_sha=r["mapSHA"],
        editor_sha=r["editorSHA"],
        protocol_sha=r["protocolSHA"],
        interpreter_sha=r["interpreterSHA"],
        steps=steps,
        first_four_ms=sum(s["reply_ms"] for s in steps[:4]) if r["clean"] else None,
        returns_median_ms=median(repeated) if repeated else None,
        returns_max_ms=max(repeated) if repeated else None,
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--export", type=int)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    if args.export:
        print(release(args.export).name)
    rows = [analyze(file) for file in sorted(PUBLIC.glob("[1-4]-*.json"))]
    for row in rows:
        path = PUBLIC / ("summary-" + str(row["index"]) + ".json")
        if path.exists() or args.check:
            enforce(row == read(path), "Summary changed")
        else:
            exclusive(path, row)
        print(
            row["index"],
            row["variant"],
            row["eligible"],
            row["first_four_ms"],
            row["returns_median_ms"],
        )
