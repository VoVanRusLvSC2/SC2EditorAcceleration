"""Validate complete private Editor runs and export timing data without document names."""
import argparse
import ast
import csv
import hashlib
import re
import statistics
from pathlib import Path

WINDOWS = ("Triggers", "UI", "Data")
ACTIONS = ("Actors", "Effects", "Abilities", "Units", "search", "clear", "fields", "XML View", "Table View")
HASH = re.compile(r"[0-9a-f]{64}")

def read_run(folder, accelerated):
    lines = (folder/"trace.txt").read_text(encoding="utf-8").splitlines()
    if not lines or lines[-1] != "closed True":
        raise ValueError(f"{folder.name} did not finish")
    dll = [line[4:] for line in lines if line.startswith("dll ")]
    if len(dll) != int(accelerated) or (dll and not HASH.fullmatch(dll[0])):
        raise ValueError("DLL identity")
    archive, = list(folder.glob("*.SC2Map"))
    fingerprint = hashlib.sha256(archive.read_bytes()).hexdigest()
    rows = {}
    for name in WINDOWS + ACTIONS:
        line, = [s for s in lines if s.startswith(name+" ")]
        sample, cycles = line[len(name)+1:].rsplit(" cycles ", 1)
        if name in WINDOWS:
            reply, ready, body = sample.split(" ", 2)
            fields = ast.literal_eval(body.split("] ", 1)[0]+"]")
        else:
            ready, *fields = sample.split()
            reply = ready
        signature = tuple(map(str, fields))
        if (len(signature) < 2 or not HASH.fullmatch(signature[1]) or int(signature[0]) <= 0
                or int(cycles) <= 0 or not 0 < float(reply) <= float(ready) < 180):
            raise ValueError(f"Bad measurement for {name}")
        rows[name] = (float(reply), float(ready), int(cycles), signature)
    if not (rows["Data"][3] == rows["Units"][3] == rows["clear"][3]
            and rows["fields"][3] == rows["Table View"][3]
            and rows["fields"][3][:2] == rows["Units"][3]
            and len(rows["fields"][3]) == 4 and int(rows["fields"][3][2]) > 0
            and HASH.fullmatch(rows["fields"][3][3])
            and rows["XML View"][3][:2] == rows["Units"][3] and int(rows["XML View"][3][2]) > 0
            and int(rows["search"][3][0]) < int(rows["clear"][3][0])):
        raise ValueError("Object, search or field mismatch")
    return fingerprint, dll, rows

def compare(pairs, output):
    results = []
    variant = fixture = None
    used = set()
    for i, (plain, fast) in enumerate(pairs, 1):
        for folder in (plain, fast):
            if folder.resolve() in used:
                raise ValueError("Reused run")
            used.add(folder.resolve())
        a, _, before = read_run(plain, False)
        b, dll, after = read_run(fast, True)
        if a != b or fixture not in (None, a) or variant not in (None, dll[0]):
            raise ValueError("Mixed maps or builds")
        fixture, variant = a, dll[0]
        events = (fast/"events.csv").read_text().splitlines()
        if not any(",grid16-attached,1025," in e for e in events):
            raise ValueError("No Data attachment")
        for name in WINDOWS + ACTIONS:
            left, right = before[name], after[name]
            if left[3] != right[3]:
                raise ValueError(f"{name} control content mismatch")
            results.append((i,name,*left[:3],*right[:3]," ".join(left[3]),variant))
    if not results:
        raise ValueError("No comparisons")
    with output.open("x", encoding="utf-8", newline="") as out:
        writer=csv.writer(out)
        writer.writerow(["pair","action","plainReply","plainReady","plainCycles",
                         "acceleratedReply","acceleratedReady","acceleratedCycles","checkedSample","dllSHA256"])
        writer.writerows(results)
    for name in WINDOWS + ACTIONS:
        subset = [r for r in results if r[1]==name]
        before, after = (statistics.median(r[k] for r in subset) for k in (3,6))
        print(f"{name:12s} {before:.3f} -> {after:.3f} s, {100*(1-after/before):+.1f}% saved, "
              f"{sum(r[6] < r[3] for r in subset)}/{len(subset)}")

if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("output",type=Path)
    cli.add_argument("--pair",nargs=2,type=Path,action="append",required=True)
    args=cli.parse_args()
    compare(args.pair,args.output)
