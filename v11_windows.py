"""Publish per-step data without pooling partial desktop attempts with clean ones."""

import argparse
import csv
import io
from pathlib import Path

from direct_open import FLAGS
from v11_desktop_report import analyze
from v11_series import enforce, read

ROOT = Path(__file__).resolve().parent
LAB = ROOT / "evidence-v11"
DESK = LAB / "primary"
DIALOGS = {
    "Open map": "launcher",
    "Dependencies": "document",
    "Find": "module",
    "Replace": "module",
    "Object picker": "Data",
    "Value picker": "Data",
    "Condition": "Triggers",
    "Action": "Triggers",
    "Properties": "UI",
    "File picker": "Import",
    "Messages": "editor",
    "Preferences": "editor",
    "Unclassified exit dialog": "editor",
}


def render():
    trials = {}
    raw = {}
    for file in sorted(DESK.glob("[1-4]-*.json")):
        data = analyze(file)
        variant = data["variant"]
        enforce(variant not in trials, "Add separate rows for replicate trials")
        trials[variant] = data
        raw[variant] = read(file)
    variants = ["stock", "V10", "V11"]
    enforce(set(variants) == set(trials), "Missing observation")
    old = read(LAB / "desktop-baseline.json")["stock"]
    history = {
        "Text": old["text"]["reply_s"],
        "UI": old["ui"]["reply_s"],
        **old["first_remaining_s"],
    }
    cols = ["window", "operation", "occurrence", "owner_context", "status", "historical_stock_ms"]
    fields = [
        "reply_ms",
        "confirm_ms",
        "confirmed",
        "useful_ms",
        "cpu_ms",
        "ui_cycles",
        "private_bytes",
        "peak_rss",
        "machine_cpu_pct",
        "eligible_run",
    ]
    cols.extend(f"{v}_{f}" for v in variants for f in fields)
    cols.extend(
        ["observed_saving_ms_vs_V10", "observed_saving_ms_vs_stock", "accepted_pairs", "spread"]
    )
    out = io.StringIO(newline="")
    writer = csv.DictWriter(out, fieldnames=cols, lineterminator="\n")
    writer.writeheader()
    for module in FLAGS:
        for op in ["first", "useful_action", "return", "reopen", "other_map"]:
            which = 2 if module == "Text" and op == "return" else 1
            for index in range(which):
                row = dict(
                    window=module,
                    operation=op,
                    occurrence=index + 1,
                    owner_context="editor",
                    status="not tested",
                    accepted_pairs=0,
                    spread="n/a",
                )
                if module in {"Terrain", "Cutscenes"}:
                    row["status"] = "3D excluded"
                if op == "first" and module in history:
                    row["historical_stock_ms"] = round(history[module] * 1000, 4)
                for v, data in trials.items():
                    matches = [
                        s
                        for s in data["steps"]
                        if s["module"] == module and (s["route"] == "return") == (op == "return")
                    ]
                    if op not in ("first", "return", "useful_action") or index >= len(matches):
                        continue
                    s = matches[index]
                    if op == "useful_action":
                        row["status"] = "content not independently verified"
                        continue
                    values = {
                        **s,
                        **s["editor"],
                        "useful_ms": s["proven_useful_ms"],
                        "eligible_run": data["eligible"],
                    }
                    row.update({v + "_" + k: values.get(k) for k in fields})
                    row["status"] = "descriptive only, partial attempt"
                for ref in ("V10", "stock"):
                    if ref + "_reply_ms" in row and "V11_reply_ms" in row:
                        row["observed_saving_ms_vs_" + ref] = round(
                            row[ref + "_reply_ms"] - row["V11_reply_ms"], 4
                        )
                writer.writerow(row)
    for window, context in DIALOGS.items():
        for op in ("open", "first_field", "cancel", "reopen"):
            status = "not tested"
            if window == "Messages" and op == "open":
                status = "observed passively, timing unavailable"
            if window == "Unclassified exit dialog" and op == "open":
                status = raw["V11"].get("error") or "unknown"
            writer.writerow(
                dict(
                    window=window,
                    operation=op,
                    owner_context=context,
                    status=status,
                    accepted_pairs=0,
                    spread="n/a",
                )
            )
    return out.getvalue()


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--write", action="store_true")
    args = p.parse_args()
    file = ROOT / "V11_WINDOWS.csv"
    data = render()
    if args.write:
        file.write_text(data, "utf-8-sig", newline="\n")
    enforce(file.read_text("utf-8-sig") == data, "Changed windows")
    print("Verified", len(data.splitlines()) - 1, "window operations")
