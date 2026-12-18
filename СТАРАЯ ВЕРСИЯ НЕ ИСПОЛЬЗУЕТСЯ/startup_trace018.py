"""Offline attribution for trusted P20 samples. No live process operations."""
import argparse
import csv
import hashlib
import io
import json
import pickle
from pathlib import Path

from acceleration018 import HOME
from bench17 import RESEARCH

P20 = Path(r"L:\SC2_Research_20261214\UnwindRuns\Trace20")
TID = 12784
ACTIVATE = 0x3B4FCB


class DataOnly(pickle.Unpickler):
    def find_class(self, *args):
        raise ValueError("unexpected object in trace")


def table(path):
    with path.open(encoding="utf-8-sig") as src:
        return list(csv.DictReader(src))


def verify(research, path, stages):
    spans = {int(x["rva"], 16): x for x in map(json.loads, path.read_text().splitlines())}
    groups = {}
    seen = set()
    for number, name in [(954,"decoder"),(955,"decoder"),(957,"link"),(958,"resolve")]:
        rows = [r for r in table(research / f"views{number}.csv") if r["build"] == "98745"]
        if len(rows) != {954:62,955:69,957:23,958:10}[number]:
            raise ValueError("incomplete research snapshot")
        for r in rows:
            start = int(r["rva"],16)
            end = start + int(r["length"])
            span = spans[start]
            if span.get("span_sha256") != r["sha256"] or int(span["end"],16) != end:
                raise ValueError(f"unverified code {start:x}")
            if number >= 957 and (not span.get("code") or
                                  list(map(lambda x:int(x,16),span["ida_extent"])) != [start,end]):
                raise ValueError(f"unverified function {start:x}")
            seen.add(start)
            groups.setdefault(name,set()).update(range(start,end))
    if len(seen) != 102 or "0x18717ad" not in spans[0x2b283c0]["call_sites"]:
        raise ValueError("unexpected 98745 dataset")
    # P962 includes the earlier P959 to P961 handler chain. Some PE ranges include trailing tables.
    # Check the whole span against the runtime image, count code bytes only.
    extra = {int(x["rva"],16): x for x in map(json.loads, stages.read_text().splitlines())}
    reference = json.loads((research/"hex962_98745.json").read_text(encoding="utf-8"))
    rows = [r for r in table(research/"views962.csv") if r["build"] == "98745"]
    names = {r["name"] for r in rows}
    initial = {"dispatch","resume","stageThree","stageSeven"}
    slots = {"slotList","slotKind","lookupKind","initKinds","fourCC","option740","option750","option760","option770"}
    if len(names)!=40 or not initial.union(slots,{"stackProbe"},{"start","stageFive","sweep","mark","activate","deactivate"}) <= names:
        raise ValueError("unexpected pipeline")
    for r in rows:
        base = int(r["rva"],16)
        n = int(r["length"])
        if r["name"]=="stackProbe":
            # Shared compiler helper, no causal attribution to this operation.
            if base!=0x270af00 or n!=81 or extra[base]["span_sha256"]!=r["sha256"]:
                raise ValueError("unverified compiler helper")
            continue
        check = reference[r["rva"]]
        if (extra[base]["span_sha256"] != r["sha256"] or not check.get("code") or
                int(check["end"],16)!=base+n or int(extra[base]["end"],16)!=base+n):
            raise ValueError("unverified dispatch")
        low, high = map(lambda x:int(x,16),extra[base]["ida_extent"])
        if low != base or not low < high <= base+n:
            raise ValueError("wrong code extent")
        group = ("slots" if r["name"] in slots else "pipeline" if r["name"] in initial else
                 "nodes" if r["name"] in {"mark","increment","bump","sweep","deactivate","activate"}
                 else "handlers")
        groups.setdefault(group,set()).update(range(base,high))
    return groups


def attribute(samples, stacks, groups):
    active = [k[0] for k in samples if k[1] == TID and ACTIVATE in stacks.get(k,())]
    low, high = min(active), max(active)
    bins = {name:dict(samples=0,main=0,root=0,walk=0,find=0,worker=0,output=0,dirty=0,
                      **{key:0 for key in groups}) for name in ("before","activation","after")}
    for k, ip in samples.items():
        t, tid = k
        row = bins["before" if t < low else "after" if t > high else "activation"]
        stack = set(stacks.get(k,()))
        row["samples"] += 1
        row["main"] += tid == TID
        root = tid == TID and ACTIVATE in stack
        row["root"] += root
        # The P110 range includes self and children. P111 explicitly excludes
        # direct instructions at possible return addresses.
        pcs = stack | {ip}
        row["walk"] += root and any(0x21d5960 <= x < 0x21d5a9e for x in pcs)
        if root and {0x21d5a15,0xbe08e9,0x21d518f} <= stack:
            row["find"] += not (0x21d5960 <= ip < 0x21d5a9e or 0xbe0880 <= ip < 0xbe0917
                                or 0x21d5160 <= ip < 0x21d524c or {0xbe08d9,0xbe08fc} & stack)
        row["worker"] += 0x31b09fc in stack
        row["output"] += 0x31b0628 in stack
        row["dirty"] += {0x31b0628,0x2e2b325,0x2d642aa,0x2d69e8d} <= stack
        for key, addresses in groups.items():
            row[key] += not pcs.isdisjoint(addresses)
    return bins


def analyze(research, folder, export, stages):
    groups = verify(research, export, stages)
    reference = table(research/"samples945.csv")
    walk = {r["trace"]:r for r in table(research/"split110.csv")}
    lookup = {r["trace"]:r for r in table(research/"split111.csv")}
    for name in ("first","second","third"):
        checks = {r["phase"]:r for r in reference if r["trace"] == name}
        buf = (folder/(name+".pkl")).read_bytes()
        sha = hashlib.sha256(buf).hexdigest()
        if sha != checks["full"]["sha256"]:
            raise ValueError("unknown P20 trace")
        samples, stacks = DataOnly(io.BytesIO(buf)).load()
        bins = attribute(samples, stacks, groups)
        for phase, row in bins.items():
            if any(row[k]!=int(checks[phase][k]) for k in ("samples","worker","output","dirty")):
                raise ValueError("P945 replay mismatch")
            if phase == "activation" and (row["root"],row["walk"],row["find"]) != (
                    int(walk[name]["root"]),int(walk[name]["total"]),int(lookup[name]["find"])):
                raise ValueError("P110/P111 replay mismatch")
            yield dict(trace=name,phase=phase,**row,sha256=sha)


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("out",type=Path)
    p.add_argument("--research",type=Path,default=RESEARCH)
    p.add_argument("--folder",type=Path,default=P20)
    p.add_argument("--ida",type=Path,default=HOME/"startup958/results.jsonl")
    p.add_argument("--stages",type=Path,default=HOME/"startup962/results.jsonl")
    args = p.parse_args()
    rows = list(analyze(args.research,args.folder,args.ida,args.stages))
    with args.out.open("x",encoding="utf8",newline="") as out:
        writer=csv.DictWriter(out,fieldnames=rows[0],lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
