"""Report unique on-stack sample counts per .pdata range. No raw user data."""
import argparse
from bisect import bisect_right
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import struct
import subprocess
from acceleration17 import HOME
from catalog_launch import GAME,SUPPORTED


def unwind(exe):
    data=exe.read_bytes()
    if hashlib.sha256(data).hexdigest()!=SUPPORTED:raise ValueError("wrong .pdata source")
    p,=struct.unpack_from("<I",data,60)
    rv,n=struct.unpack_from("<II",data,p+24+112+24)
    section=p+24+struct.unpack_from("<H",data,p+20)[0]
    for i in range(struct.unpack_from("<H",data,p+6)[0]):
        _,r,size,off=struct.unpack_from("<4I",data,section+i*40+8)
        if r<=rv and rv+n<=r+size:break
    else:raise ValueError("unmapped unwind directory")
    entries=sorted((r,e) for r,e,_ in struct.iter_unpack("<III",data[off+rv-r:off+rv-r+n]))
    starts=[r for r,e in entries]
    def lookup(addr):
        index=bisect_right(starts,addr)-1
        return starts[index] if index>=0 and addr<entries[index][1] else 0
    return lookup


def report(folder,raw=None):
    run=json.loads((folder/"run.json").read_text(encoding="utf8"))
    row=run["samples"][-1]
    if not run["instrumented"] or row["name"]!=run["scenario"]:raise ValueError("incomplete")
    if raw is None:
        meta=json.loads((folder/"image.json").read_text(encoding="utf8"))
        if (row["process"]["pid"]!=meta["pid"] or row["tid"]!=meta["tid"] or
                meta["name"].lower()!="sc2editor_x64.exe"):raise ValueError("wrong image")
        etl,=folder.glob("*.etl")
        raw=subprocess.check_output([HOME/"bin"/"trace17.exe",etl,str(meta["pid"]),
                                     str(meta["tid"]),str(meta["image"])],text=True)
    lookup=unwind(GAME/"Support64/SC2Editor_x64.exe")
    inclusive,exclusive,leaf,paths=Counter(),Counter(),Counter(),Counter()
    total=0
    stacks=0
    for line in raw.splitlines():
        stamp,ip,*frames=line.split(",")
        if "qpc_start" in row and not row["qpc_start"]<=int(stamp)<=row["qpc_end"]:continue
        total+=1
        own=lookup(int(ip,16))
        stack=[lookup(int(s,16)) for s in frames]
        if frames:stacks+=1
        inclusive.update(set(stack+[own]))
        exclusive[own]+=1
        leaf[next((v for v in stack if v),0)]+=1
        paths[tuple(k for k in stack[:7] if k)]+=1
    if not stacks:raise ValueError("no image frames")
    with (folder/"hot.csv").open("w",encoding="utf8",newline="") as out:
        writer=csv.writer(out,lineterminator="\n")
        writer.writerow(["scenario","rva","total","image_stacks","inclusive","self","innermost"])
        for f,n in inclusive.most_common():
            if f:writer.writerow([run["scenario"],hex(f),total,stacks,n,exclusive[f],leaf[f]])
    print(folder.name,total,stacks)
    for name,c in (("self",exclusive),("leaf",leaf),("in",inclusive)):
        print(name," ".join(f"{r:x}={n}" for r,n in c.most_common(14)))
    for path,n in paths.most_common(6):print(n," ".join(f"{x:x}" for x in path))


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("folder",type=Path)
    opt=parser.parse_args()
    report(opt.folder)
