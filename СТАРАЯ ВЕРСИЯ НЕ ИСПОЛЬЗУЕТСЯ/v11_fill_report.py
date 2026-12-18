"""Rebuild per-tree insertion boundaries. Durations overlap between different trees."""

import argparse
import json
from pathlib import Path
from statistics import median

from bench_v11_trace import percentile
from v11_series import enforce, exclusive, read


def boundaries(profile):
    hz = profile["frequency"]
    enforce(not profile["dropped"] and hz, "Incomplete profile")
    current = {}
    trees = []
    for e in profile["events"]:
        i = e["instance"]
        key = e["tag"]
        ms = e["at_ns"] / 1e6
        if key == "local-tree":
            t = dict(
                instance=i,
                id=e["control_id"],
                module=e.get("target"),
                at=ms,
                steps=[],
                flags=None,
                stopped=None,
                first=None,
                marks={},
                completed=0,
                held=[],
                totals=None,
                last=None,
                forwarded=bool(e["detail"]),
                traffic=[],
                progress=[],
            )
            trees.append(t)
            current[i] = t
            continue
        if not i or i not in current:
            continue
        t = current[i]
        n = e["count"]
        if key == "tree-progress":
            t["progress"].append([ms, n, e["detail"]])
        elif key == "tree-volume":
            t["traffic"].append(dict(at=ms, total=n, read=e["detail"]))
        elif key in ("tree-reads", "tree-size", "tree-writes") and t["traffic"]:
            slot = t["traffic"][-1]
            k1, k2 = {
                "tree-reads": ("next", "label"),
                "tree-size": ("count", "rect"),
                "tree-writes": ("insert", "change"),
            }[key]
            enforce(k1 not in slot and k2 not in slot, "Repeated counters")
            slot[k1] = n
            slot[k2] = e["detail"]
        elif key == "local-first":
            t["first"] = ms
        elif key == "batch-check":
            flags = e["detail"]
            t["flags"] = [
                name
                for j, name in enumerate(
                    (
                        "visible",
                        "visibleStyle",
                        "editable",
                        "rootShown",
                        "literal",
                        "owner",
                        "experiment",
                    )
                )
                if flags & 1 << j
            ]
        elif key in ("batch-start", "batch-end", "batch-host"):
            t["held"].append([key, ms, n])
        elif key in ("fill-step", "fill-mark", "fill-total"):
            total = e["elapsed_ns"] / 1e6
            enforce(n >= t["completed"] and total >= 0, "Nonmonotonic sequence")
            t["completed"] = n
            if key == "fill-mark":
                t["marks"][str(e["detail"])] = [ms, n, total]
            elif key == "fill-step":
                t["steps"].append([ms, n, total])
            else:
                enforce(not t["totals"], "Duplicate aggregate")
                t["totals"] = dict(ms=total, nested=e["detail"])
        elif key == "fill-last":
            enforce(t["totals"] is not None and n == t["completed"], "Incomplete close")
            t["last"] = ms - e["detail"] * 1000 / hz
            t["totals"]["longest"] = e["elapsed_ns"] / 1e6
            enforce(t["totals"]["longest"] <= t["totals"]["ms"], "Invalid maximum")
            t["stopped"] = ms
    for t in trees:
        last = 0
        for obs in t["traffic"]:
            enforce(obs["total"] >= last and obs["total"] >= obs["read"], "Cumulative volume")
            last = obs["total"]
            if "change" in obs:
                enforce(
                    sum(obs[k] for k in ("next", "label", "count", "rect")) == obs["read"],
                    "Read counts",
                )
                enforce(
                    obs["read"] + obs["insert"] + obs["change"] <= obs["total"], "Message total"
                )
            else:
                enforce(not profile["finished"], "Truncated control profile")
    return trees


def standalone(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "records.jsonl").read_text("utf8").splitlines()]
    result = {}

    def stats(x):
        return dict(n=len(x), median=median(x), p95=percentile(x), maximum=max(x))

    for flag in meta["flags"]:
        records = []
        for r in rows:
            if r["flag"] != flag:
                continue
            for sample in r["samples"]:
                if not sample.get("profile"):
                    continue
                windows = boundaries(sample["profile"])
                base = sample["rows"][0]["start"]
                for t, trial in zip(windows, sample["rows"], strict=True):

                    def ms(k):
                        return (trial[k] - base) * 1000 / sample["hz"]

                    elapsed = ms("after") - ms("before")
                    total = t["totals"]
                    enforce(
                        t["completed"] == meta["n"]
                        and total["nested"] == 0
                        and 0 < total["ms"] <= elapsed
                        and ms("before") <= t["first"] <= t["last"] <= ms("after") + 0.1
                        and bool(t["held"]) == (not bool(flag & 30)),
                        "Timing boundaries",
                    )
                    records.append(
                        dict(
                            fill=elapsed,
                            dispatch=total["ms"],
                            peak=total["longest"],
                            ratio=total["ms"] / elapsed,
                            show=ms("visible") - ms("after"),
                        )
                    )
        enforce(
            len(records) == meta["groups"] * 3 * meta["rounds"] // 2, "Sampling group incomplete"
        )
        result[str(flag)] = {key: stats([x[key] for x in records]) for key in records[0]}
    return result


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("target", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    if args.source.is_dir():
        result = standalone(args.source)
    else:
        result = boundaries(read(args.source)["profile"])
    if args.check:
        enforce(read(args.target) == result, "Incomplete report")
    else:
        exclusive(args.target, result)
    print("Verified", args.target.name)
