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
    schedule=[line for line in lines if line.startswith("schedule ")]
    if schedule and (schedule not in (["schedule 16384 32"],["schedule 32 32"])
                     or (schedule==["schedule 16384 32"] and "restored True" not in lines)):
        raise ValueError("Worker priority was not verified or restored")
    background=[line.split() for line in lines if line.startswith("background ")]
    if background:
        from load16 import LIMIT
        if (len(background)!=1 or background[0][1]!="ok" or len(background[0])!=16 or
                not all(0<=float(x)<=LIMIT for x in background[0][2:])):
            raise ValueError("High or incomplete background CPU measurements")
    return (fingerprint,tuple(schedule),bool(background)), dll, rows

def native_profile(lines):
    marks = []
    for line in lines:
        tick, key, a, b = line.split(",")
        if not tick.isdecimal() or not a.isdecimal() or not b.isdecimal():
            raise ValueError("Malformed event")
        marks.append((key, int(a), int(b)))
    if not any(key == "grid16-attached" and a == 1025 for key,a,b in marks):
        raise ValueError("No Data attachment")
    if not any(key == "grid16-rect" and a > 0 for key,a,b in marks):
        raise ValueError("No cached row geometry")
    commands = [(a,b) for key,a,b in marks if key in ("command16", "command16-nochange")]
    if len(commands) != 9:
        raise ValueError("Incomplete module, category or XML commands")
    trees = sorted(a for key,a,b in marks if key=="opening16-attached")
    if trees not in ([],[1,2]):
        raise ValueError("Only one tree confirmed")
    cells = any(key=="grid16-repeat" and a>0 for key,a,b in marks)
    links=[(i,a) for i,(key,a,b) in enumerate(marks) if key=="links16-attached"]
    reads=[(i,a) for i,(key,a,b) in enumerate(marks) if key=="links16-reads"]
    if links or reads:
        if (trees or [a for _,a in links]!=[2,1] or len(reads)!=2 or
            not (links[0][0]<reads[0][0]<links[1][0]<reads[1][0]) or min(a for _,a in reads)<=0):
            raise ValueError("Missing or incomplete navigation cache")
    early=any(key=="grid16-attached" and b==1 for key,a,b in marks)
    if early:
        end=[i for i,(key,a,b) in enumerate(marks) if key in ("command16","command16-nochange")][2]
        before=marks[:end]
        if not (any(key=="grid16-attached" and a==1025 and b==1 for key,a,b in before)
                and any(key in ("grid16-first","grid16-first-rect") and a>0 for key,a,b in before)):
            raise ValueError("Early Data cache did not serve initial fill")
    return bool(trees),cells,bool(links),early


def compare(pairs, output, require_first=False):
    results = []
    variant = fixture = profile = None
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
        active = native_profile(events)
        if require_first and (not a[2] or active!=(False,False,True,True)):
            raise ValueError("Need early Data, both tree caches and load measurements")
        if profile is not None and profile != active:
            raise ValueError("Mixed native profiles")
        profile = active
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
    cli.add_argument('--require-first',action='store_true')
    args=cli.parse_args()
    compare(args.pair,args.output,args.require_first)
