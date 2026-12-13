"""Merge already anonymized event sources into one QPC timeline per primary run."""

import csv
from argparse import ArgumentParser
from io import StringIO

from v11_clock import Anchor
from v11_desktop_report import PUBLIC, validate_private
from v11_series import enforce, exclusive, read

COLUMNS = (
    "attempt",
    "variant",
    "excluded",
    "relative_ns",
    "clock",
    "source",
    "event",
    "step",
    "module",
    "control",
    "priority",
    "ui_priority",
    "kernel_ns",
    "user_ns",
    "ui_kernel_ns",
    "ui_user_ns",
    "ui_cycles",
    "read_operations",
    "read_bytes",
    "write_operations",
    "write_bytes",
    "private",
    "rss",
    "peak_rss",
    "handles",
    "gdi",
    "user",
    "sample_ns",
    "number",
)
PROOFS = (
    "inventory_ns",
    "root_seen_ns",
    "selection_start_ns",
    "selection_return_ns",
    "caret_check_ns",
)


def combine(data):
    validate_private(data)
    enforced = bool(data["clean"])
    enforce(enforced != data["excluded"], "Eligibility mismatch")
    rows = []

    def add(t, source, event, clock="QPC", **kw):
        enforce(type(t) is int and t >= 0 and event and source, "Bad timeline")
        rows.append(
            dict(
                attempt=data["index"],
                variant=data["variant"],
                excluded=int(not enforced),
                relative_ns=t,
                clock=clock,
                source=source,
                event=event,
                **kw,
            )
        )

    add(0, "observer", "origin")
    for field in ("process_observed_ns", "exit_ns"):
        if field in data:
            add(data[field], "observer", field[:-3])
    if data.get("firstWindow") is not None:
        add(round(data["firstWindow"] * 10**9), "observer", "first-window")
    for when in data.get("verified_libraries_ns", []):
        add(when, "observer", "library-check")
    for r in data.get("launch", []):
        add(
            r["at_ns"],
            "launcher",
            r["event"],
            module=r.get("module"),
            priority=r.get("priority"),
            number=r.get("bytes", r.get("wakeups")),
        )
    profile = data.get("profile") or data.get("profile_before_exit")
    if profile:
        enforce(len(profile["events"]) == profile["records"], "Unexpected profile length")
        for r in profile["events"]:
            add(
                r["at_ns"],
                "catalog",
                r["tag"],
                control=r["control_id"],
                module=r.get("target"),
                number=r["count"],
            )
    elif data.get("catalog_time"):
        anchor = Anchor(**data["anchor"])
        for r in data["catalog_time"]:
            add(
                anchor.approximate(r["tick_ms"]),
                "catalog",
                r["event"],
                "approx-tick",
                control=r["id"],
                number=r["n"],
            )
    for i, step in enumerate(data["steps"], 1):
        info = dict(step=i, module=step["module"])
        base = step["command_ns"]
        add(base, "observer", step["route"], **info)
        for k, t in step["offset_ns"].items():
            if t is not None:
                add(base + t, "observer", k, **info)
        for k in PROOFS:
            t = step["proof"].get(k)
            if t is not None:
                add(base + t, "control-check", k[:-3], **info)
    for i, r in enumerate(data["counters"]["samples"]):
        for k in ("editor", "helper"):
            x = r.get(k)
            if x:
                fields = {col: x[col] for col in COLUMNS[10:-1] if col in x}
                add(x["at"], k, r["marker"], number=i, **fields)
    rows.sort(key=lambda r: r["relative_ns"])
    return rows


def series(rows):
    out = StringIO(newline="")
    writer = csv.DictWriter(out, fieldnames=COLUMNS, lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return out.getvalue()


def segments(data):
    parts = []
    samples = data["counters"]["samples"]
    for i, s in enumerate(data["steps"], 1):
        if "reply" not in s.get("samples", {}):
            continue
        lo = s["firstSample"]
        hi = s["samples"]["reply"]
        sub = samples[lo : hi + 1]
        enforce(sub and len(sub) == hi - lo + 1, "Bad interval")
        points = []
        for a, b in zip(sub, sub[1:]):
            x, y = a["editor"], b["editor"]
            dt = y["at"] - x["at"]
            enforce(dt > 0, "Overlapping samples")

            def change(key):
                return y[key] - x[key]

            def extra(key):
                return (
                    b["helper"][key] - a["helper"][key]
                    if a.get("helper") and b.get("helper")
                    else None
                )

            points.append(
                dict(
                    begin_ns=x["at"] - s["command_ns"],
                    end_ns=y["at"] - s["command_ns"],
                    ui_cycles=change("ui_cycles"),
                    ui_account_ns=change("ui_user_ns") + change("ui_kernel_ns"),
                    read_bytes=change("read_bytes"),
                    helper_read_bytes=extra("read_bytes"),
                    priority=(x["priority"], y["priority"]),
                )
            )
        if not points:
            continue
        origin = s["command_ns"]
        for p in points:
            p["priority"] = list(p["priority"])
        focus = [p for p in points if p["begin_ns"] >= 0 and p["end_ns"] <= s["offset_ns"]["reply"]]

        def compute(kept):
            return dict(
                observations=len(kept),
                duration_ns=sum(t["end_ns"] - t["begin_ns"] for t in kept),
                cycles=sum(t["ui_cycles"] for t in kept),
                ui_account_ns=sum(t["ui_account_ns"] for t in kept),
                read_bytes=sum(t["read_bytes"] for t in kept),
                zero_account=sum(t["ui_account_ns"] == 0 for t in kept),
                zero_cycles=sum(t["ui_cycles"] == 0 for t in kept),
                same_priority=sorted(set(v for t in kept for v in t["priority"])),
            )

        parts.append(
            dict(
                step=i,
                module=s["module"],
                command=origin,
                route=s["route"],
                all_bracketing=compute(points),
                strictly_inside=compute(focus),
                intervals=points,
            )
        )
    return dict(attempt=data["index"], excluded=data["excluded"], steps=parts)


def publish(folder, check):
    for p in sorted(folder.glob("[1-4]-*.json")):
        data = read(p)
        events = combine(data)
        csvpath = folder / f"timeline-{data['index']}.csv"
        content = series(events)
        if csvpath.exists() or check:
            enforce(csvpath.read_text("utf8") == content, "Changed chronology")
        else:
            with csvpath.open("x", encoding="utf8", newline="\n") as out:
                out.write(content)
        path = folder / f"intervals-{data['index']}.json"
        result = segments(data)
        if path.exists() or check:
            enforce(read(path) == result, "Changed counter windows")
        else:
            exclusive(path, result)
        print(csvpath.name, len(events), len(result["steps"]))


if __name__ == "__main__":
    p = ArgumentParser(description=__doc__)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    publish(PUBLIC, args.check)
