"""Verify a height stroke from four saved copies, without controlling Galaxy Editor."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from archive import read_entry


def read_heights(path):
    if path.is_dir():
        path=path/"t3HeightMap"
    if path.name.casefold()=="t3heightmap":
        return path.read_bytes()
    return read_entry(path, "t3HeightMap")


def grid(data):
    if len(data)<32 or data[:4]!=b"HMAP":
        raise ValueError("Expected t3HeightMap (HMAP)")
    version,w,h=struct.unpack_from("<III",data,4)
    if version!=101 or not (0<w<=8192 and 0<h<=8192) or 32+6*w*h!=len(data):
        raise ValueError("Unsupported HMAP layout")
    return w,h,memoryview(data)[32:]


def verify(before,stroke,undo,redo,box):
    w,h,initial=grid(before)
    x0,y0,x1,y1=box
    if not (0<=x0<x1<=w and 0<=y0<y1<=h):
        raise ValueError("Invalid half-open rectangle in HMAP sample coordinates")
    arrays=[grid(v) for v in (stroke,undo,redo)]
    if not all((a,b)==(w,h) for a,b,_ in arrays):
        raise ValueError("Height grid changed dimensions")
    changed,reverted,repeated=[v for _,_,v in arrays]
    inside=outside=height_changes=0
    for y in range(h):
        start=y*w*6
        if initial[start:start+6*w]==changed[start:start+6*w]:
            continue
        for x in range(w):
            i=start+x*6
            if initial[i:i+6]==changed[i:i+6]:
                continue
            if x0<=x<x1 and y0<=y<y1:
                inside+=1
                a,b=struct.unpack_from("<HH",initial,i)
                c,d=struct.unpack_from("<HH",changed,i)
                height_changes+=int(a+b!=c+d)
            else:
                outside+=1
    undo_ok=initial==reverted
    redo_ok=changed==repeated
    return dict(width=w,height=h,box=list(box),changedInside=inside,changedOutside=outside,
                heightChangesInside=height_changes,undoRestored=undo_ok,redoRestored=redo_ok,
                verified=bool(height_changes and not outside and undo_ok and redo_ok),
                payloadSha256=[hashlib.sha256(v).hexdigest() for v in (initial,changed,reverted,repeated)])


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("copies",type=Path,nargs=4,metavar="COPY",help="baseline, stroke, undo, redo")
    parser.add_argument("--box",type=int,nargs=4,required=True,metavar=("X0","Y0","X1","Y1"),
                        help="Expected region in file sample order, end coordinates excluded")
    args=parser.parse_args()
    paths=[v.resolve(strict=True) for v in args.copies]
    if len(set(paths))!=4:
        parser.error("Provide four different files or component directories")
    result=verify(*(read_heights(p) for p in paths),args.box)
    print(json.dumps(result,indent=2))
    raise SystemExit(0 if result["verified"] else 1)
