"""Recalculate navigation and closing trials. Times ending in Us are microseconds."""

import argparse
import csv
import io
from pathlib import Path

import bench_v11_branches as branches
import bench_v11_choice as choice
import bench_v11_query as navigation
import bench_v11_retire as closing
from v11_series import enforce, read

ROOT = Path(__file__).resolve().parent / "evidence-v11"


def flatten(name, meta, summary):
    case = meta["case"]
    kind = name.split("-", 1)[0]
    pick = kind == "query"
    module = "UI" if case[0] == 18 else "Triggers"
    if kind == "branches":
        nodes, actions = case[1] * case[2], 2
    elif kind == "choice":
        nodes, actions = case[2:4]
    elif pick:
        nodes, actions = case[1] * (case[2] + case[3]), case[4]
    else:
        nodes, actions = case[1], 1
    for i, arm in enumerate(meta["arms"]):
        s = summary["stats"][arm]
        found = int(s["found"]["median"]) if pick else ""
        for metric, values in s.items():
            n = values["n"]
            enforce(n == meta["groups"], "Count mismatch")
            row = dict(
                study=name,
                module=module,
                nodes=nodes,
                armsInGroup=len(meta["arms"]),
                arm=arm,
                processes=n,
                processesWithOtherWork=summary["busy"],
                actionsPerProcess=actions,
                additionalChecks=100 if kind == "branches" and arm != "stock" else 0,
                alteredState=summary.get("changedState", {}).get(arm, ""),
                foundPerProcess=found,
                measure=metric,
                median=values["median"],
                p95=values["p95"],
                maximum=values["maximum"],
            )
            # No speed comparison if the established path could not be resolved.
            prior = [
                (k, summary["pairs"][k + "-" + arm][metric])
                for k in meta["arms"][:i]
                if metric in summary["pairs"].get(k + "-" + arm, {})
            ]
            if not prior:
                yield dict(**row, reference="", change="", lower="", higher="")
            for ref, delta in prior:
                yield dict(
                    **row,
                    reference=ref,
                    change=delta["median"],
                    lower=delta["lower"],
                    higher=delta["higher"],
                )


def render(root=ROOT):
    out = io.StringIO()
    writer = None
    count = 0
    for category, method in [
        ("query", navigation.report),
        ("retire", closing.report),
        ("choice", choice.report),
        ("branches", branches.report),
    ]:
        for folder in sorted(root.glob(category + "-*")):
            if not folder.is_dir():
                continue
            meta = read(folder / "meta.json")
            summary = method(folder)
            enforce(summary == read(folder / "summary.json"), "Rerun " + folder.name)
            for row in flatten(folder.name, meta, summary):
                if writer is None:
                    writer = csv.DictWriter(out, fieldnames=list(row), lineterminator="\n")
                    writer.writeheader()
                writer.writerow(row)
                count += 1
    enforce(count > 0, "No studies")
    return out.getvalue(), count


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--write", action="store_true")
    args = p.parse_args()
    target = ROOT / "query-table.csv"
    text, n = render()
    if args.write:
        target.write_text(text, encoding="utf-8-sig", newline="\n")
    else:
        enforce(target.read_text("utf-8-sig") == text, "CSV drift")
    print("Verified", n, "rows")
