"""Reconstruct the archived primary desktop attempts. No editor or Win32 calls."""

import argparse
import json
from pathlib import Path
from statistics import median

from compare_primary_v10 import compare

ROOT = Path(__file__).resolve().parent


def read(folder, name):
    return json.loads((folder / f"{name}.json").read_text("utf-8-sig"))


def segment(run):
    text, ui = run["steps"][:2]
    between = run["steps"][4:]
    origin = ui["at"] - ui["seconds"]
    if origin <= text["confirmedAt"]:
        raise ValueError("UI command must follow confirmed Text")
    return {
        "text": {
            "launch_to_creation_s": run["editorCreated"],
            "creation_to_first_window_s": run["firstWindow"] - run["editorCreated"],
            "first_window_to_caption_s": text["caption"] - run["firstWindow"],
            "caption_to_reply_s": text["seconds"] - text["caption"],
            "reply_s": text["seconds"],
        },
        "ui": {
            "command_s": origin,
            "first_eligible_caption_s": ui["caption"],
            "caption_to_reply_s": ui["seconds"] - ui["caption"],
            "reply_s": ui["seconds"],
            "second_reply_after_command_s": ui["confirmedAt"] - origin,
            "foreground": ui["foreground"],
            "active_at_first_reply": ui["active"],
            "active_at_second_reply": ui["activeAtCheck"],
        },
        "between_confirmations": {
            "wall_s": ui["confirmedAt"] - text["confirmedAt"],
            "editor_process_cpu_s": ui["cpu"] - text["cpu"],
            "peak_working_set_change_mib": ui["peakMiB"] - text["peakMiB"],
        },
        "busy_during_ui": [
            {
                "at_s": row["at"] - origin,
                "duration_s": row["cleared"] - row["at"],
                "document": row["document"],
            }
            for row in run["busy"]
            if row["at"] < ui["at"] and row["cleared"] > origin
        ],
        "first_remaining_s": {step["module"]: step["seconds"] for step in run["steps"][2:4]},
        "returns_s": {
            name: median(s["seconds"] for s in between if s["module"] == name)
            for name in sorted({s["module"] for s in between})
        },
    }


def analyze(folder):
    stock, v10 = read(folder, "stock"), read(folder, "interrupted")
    pair = compare(stock, v10, partial=True)
    if pair["overlap"]:
        raise ValueError("Concurrent editor or game")
    a, b = segment(stock), segment(v10)
    caption = b["ui"]["first_eligible_caption_s"] - a["ui"]["first_eligible_caption_s"]
    answer = b["ui"]["caption_to_reply_s"] - a["ui"]["caption_to_reply_s"]
    if abs(caption + answer - pair["rows"][1]["delta_ms"] / 1000) > 1e-8:
        raise ValueError("Timing decomposition mismatch")
    catalog = v10["receipt"]["catalog"]
    return {
        "scope": "One primary desktop attempt per variant. V10 interrupted after UI.",
        "eligibility": "First observation of matching top, visible, enabled document frame with menu. Not first paint.",
        "mapSHA": stock["mapSHA"],
        "editorSHA": stock["editorSHA"],
        "stock": a,
        "v10": b,
        "difference_ui_s": {
            "command_to_observed_caption": caption,
            "observed_caption_to_first_response": answer,
        },
        "verified_events": {
            k: catalog.get(k, 0)
            for k in ("extension-ready", "label-start", "module-probe", "attached-ui")
        },
        "route": pair,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--folder", type=Path, default=ROOT / "evidence-v10/primary")
    parser.add_argument("--check", type=Path)
    parser.add_argument("--save", type=Path)
    args = parser.parse_args()
    result = analyze(args.folder)
    if args.check and json.loads(args.check.read_text("utf8")) != result:
        raise SystemExit("Baseline mismatch")
    if args.save:
        with args.save.open("x", encoding="utf8", newline="\n") as f:
            json.dump(result, f, ensure_ascii=False, indent=2)
            f.write("\n")
    print(result["difference_ui_s"])
    print(result["verified_events"])
