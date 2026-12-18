"""Recount archived Editor sample stacks by build, QPC and exact return address."""
import argparse
import csv
from collections import Counter
import json
from pathlib import Path
import subprocess

from acceleration018 import HOME
from bench17 import RESEARCH, SUPPORTED, digest
from project_paths import GAME

SOURCES = ("Data2", "UI3", "Triggers4", "Actors3", "Models3")
# Exact 98745 return PCs, not function starts. A stack can cross several of them.
GROUPS = {
    "data_advance": (0x6a23c7,),
    "data_begin": (0x6a22e8,),
    "data_advance_build": (0x6a23c7, 0x2df575),
    "advance_open": (0x6a23c7, 0x2df575, 0x2deaeb),
    "advance_query_a": (0x6a23c7, 0x2df575, 0x2de8bc),
    "advance_query_b": (0x6a23c7, 0x2df575, 0x2de9ca),
    "advance_query_c": (0x6a23c7, 0x2df575, 0x2debac),
    "advance_access": (0x6a23c7, 0x2df575, 0x2dea3e),
    "grid_forward": (0x1f3030f,),
    "grid_write": (0x1f2fd5e,),
    "grid_write_forward": (0x1f2fd5e, 0x1f3030f),
    "measure_acquire": (0x1f3e711,),
    "measure_font": (0x1f3e72b,),
    "measure_extent": (0x1f3e7a7,),
    "measure_release": (0x1f3e7c3,),
    "tree_param": (0x1f399ce,),
    "tree_caption": (0x1f398fa,),
    "tree_child": (0x1f3d676,),
    "tree_next": (0x1f3d6bf,),
    "trigger_build": (0x8ccb2b,),
    "trigger_service": (0x8ccb2b, 0x2535b7),
}


def catalog(root, evidence):
    spans = {int(x["rva"], 16): x for x in map(json.loads, evidence.read_text().splitlines())}
    def table(number):
        with (root/f"views{number}.csv").open(encoding="utf-8-sig") as src:
            records = [r for r in csv.DictReader(src) if r["build"] == "98745"]
        result = {}
        for r in records:
            base = int(r["rva"], 16)
            x = spans[base]
            if (x["span_sha256"] != r["sha256"] or int(x["end"], 16) != base+int(r["length"])
                    or not x.get("code")):
                raise ValueError(f"unverified span {base:x}")
            result[int(r["op"])] = base
        return result
    pool, cache = table(943), table(945)
    if len(pool) != 10 or len(cache) != 9:
        raise ValueError("incomplete research")
    markers = (pool[0]+0x7c, pool[1]+0x148, cache[0]+0x15, cache[3]+0xda, cache[7]+0x20d)
    if markers != (0x31b09fc, 0x31b0628, 0x2e2b325, 0x2d642aa, 0x2d69e8d):
        raise ValueError("unexpected build")
    return markers


def count(lines, sample, markers):
    worker, output, task, publish, dirty = markers
    ui = sample["tid"]
    counts = Counter(other_image=0)
    for line in lines:
        tid, stamp, ip, *frames = line.split(",")
        if not sample["qpc_start"] <= int(stamp) <= sample["qpc_end"]:
            continue
        pcs = {int(r, 16) for r in frames}
        if int(tid) == ui:
            counts["ui"] += 1
            counts["ui_image"] += bool(pcs)
            for name, targets in GROUPS.items():
                counts[name] += pcs.issuperset(targets)
            # Sampled IP only, from inside the loop. Never infer a call count.
            counts["slot_scan_ip"] += 0x1f39ee0 <= int(ip,16) < 0x1f39ef6
        elif not pcs:
            continue
        else:
            counts["other_image"] += 1
        counts["worker"] += worker in pcs
        counts["output"] += output in pcs
        counts["index"] += pcs.issuperset((output, task))
        counts["dirty"] += pcs.issuperset((output, task, publish, dirty))
    if not counts["ui_image"]:
        raise ValueError("no main-thread image frames")
    return dict(counts)


def capture(folder, markers, tool):
    run = json.loads((folder/"run.json").read_text(encoding="utf8"))
    image = json.loads((folder/"image.json").read_text(encoding="utf8"))
    s = run["samples"][-1]
    if (run["editor"] != SUPPORTED or not run["instrumented"] or not run["complete"]
            or run["scenario"] != s["name"] or s["check"] != "priority-action"
            or s["tid"] != image["tid"] or s["process"]["pid"] != image["pid"]
            or image["name"].lower() != "sc2editor_x64.exe" or not image["image"]):
        raise ValueError("wrong image or activity")
    source, = folder.glob("*.etl")
    raw = subprocess.check_output([tool, source, str(image["pid"]), str(image["tid"]),
                                   str(image["image"]), "--editor"], text=True,
                                  creationflags=subprocess.CREATE_NO_WINDOW)
    result = count(raw.splitlines(), s, markers)
    if (folder/"hot.csv").is_file():
        with (folder/"hot.csv").open() as f:
            old = next(csv.DictReader(f))
        if (result["ui"],result["ui_image"]) != (int(old["total"]),int(old["image_stacks"])):
            raise ValueError("sample coverage differs from archived report")
    return dict(scenario=s["name"], variant=run["variant"], source_sha256=digest(source),
                background_max=max(run["load"]), diagnostic_only=True, **result)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("out", type=Path)
    parser.add_argument("--sources", type=Path, nargs="+")
    parser.add_argument("--research", type=Path, default=RESEARCH)
    parser.add_argument("--ida", type=Path, default=HOME/"diagnosis/ida/results.jsonl")
    args = parser.parse_args()
    if digest(GAME/"Support64/SC2Editor_x64.exe") != SUPPORTED:
        raise ValueError("unsupported installed build")
    markers = catalog(args.research, args.ida)
    folders = args.sources or [HOME.parents[1]/"stable/native"/key for key in SOURCES]
    results = [capture(d, markers, HOME/"bin/trace17.exe") for d in folders]
    with args.out.open("x", encoding="utf8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=results[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(results)


if __name__ == "__main__":
    main()
