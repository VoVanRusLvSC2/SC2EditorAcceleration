"""One checked CSV for independent first displays, with all time intervals in ms."""

import argparse
import csv
import io
from pathlib import Path

from bench_v11_shapes import parse, report
from v11_series import enforce, read

ROOT = Path(__file__).resolve().parent / "evidence-v11"
FIELDS = (
    "fill",
    "show",
    "beforeUse",
    "expand",
    "afterUse",
    "ready",
    "total",
    "cycles",
    "private",
    "peak",
)
EXTRA = ("gdi", "handles", "user", "batch", "startBatch")


def flatten(name, meta, summary):
    for shape in meta["shapes"]:
        result = summary["results"][shape]
        stride, depth = parse(shape)
        for i, arm in enumerate(meta["arms"]):
            refs = meta["arms"][:i] or [None]
            for ref in refs:
                left = result["stats"].get(ref)
                right = result["stats"][arm]
                pair = result["pairs"][ref + "-" + arm] if ref else {}
                n = right["ready"]["n"]
                enforce(n == meta["groups"], "Count mismatch")
                row = dict(
                    study=name,
                    module="Triggers" if meta["flags"] & 8 else "UI",
                    flags=meta["flags"],
                    script=meta.get("script", "default"),
                    processesWithOtherWork=summary["busy"],
                    nodes=meta["n"],
                    stride=stride,
                    depth=depth,
                    readCalls=3 * meta["n"] * (meta.get("readback") or 0),
                    samples=n,
                    reference=ref or "",
                    arm=arm,
                )
                for key in FIELDS:
                    for side, values in (("base", left), ("test", right)):
                        for quantile in ("median", "p95", "maximum"):
                            row[f"{key}_{side}_{quantile}"] = (
                                round(values[key][quantile], 5) if values else ""
                            )
                    for q in ("change", "wins", "losses"):
                        row[f"{key}_paired_{q}"] = round(pair[key][q], 5) if pair else ""
                for key in EXTRA:
                    row[key + "_test_median"] = right[key]["median"]
                yield row


def render(root=ROOT):
    out = io.StringIO(newline="")
    writer = None
    count = 0
    for p in sorted(root.glob("shapes-*")):
        if not p.is_dir() or p.name == "shapes-guard-late-5000-0":
            continue
        meta = read(p / "meta.json")
        summary = report(p)
        enforce(summary == read(p / "summary.json"), "Rerun " + p.name)
        for row in flatten(p.name, meta, summary):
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
    target = ROOT / "shapes-table.csv"
    text, n = render()
    if args.write:
        target.write_text(text, encoding="utf-8-sig", newline="\n")
    else:
        enforce(target.read_text("utf-8-sig") == text, "CSV drift")
    print("Verified", n, "rows")
