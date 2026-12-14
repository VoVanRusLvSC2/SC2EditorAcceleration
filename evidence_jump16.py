"""Check a full ABBA series of Data filter vs quick jump before exporting."""
import argparse
import csv
import hashlib
from pathlib import Path
from statistics import median

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def validate(folders,dll):
    if len(set(f.resolve() for f in folders))!=4:
        raise ValueError("Expected four distinct runs")
    rows=[]
    identity=None
    for pos,(path,action) in enumerate(zip(folders,("filter","jump","jump","filter")),1):
        trace=(path/"trace.txt").read_text(encoding="utf-8").splitlines()
        if trace[-3:]!=["verified True","restored True","closed True"] or "schedule 16384 32" not in trace:
            raise ValueError("Missing completion or restoration")
        source,=path.glob("*.SC2Map")
        text,=[line.split()[2] for line in trace if line.startswith("Text ")]
        counts,=[line.split(" [",1)[1].split("]",1)[0] for line in trace if line.startswith("Data ")]
        hashes=[s[4:] for s in trace if s.startswith("dll ")]
        if hashes!=([digest(dll)] if action=="jump" else []):
            raise ValueError("Unexpected binary")
        if hashes:
            marks=[s.split(",")[1:] for s in (path/"events.csv").read_text().splitlines()]
            for tag in [["jump16-snapshot","1097","0"],["jump16-close","1","0"]]:
                if marks.count(tag)!=1:raise ValueError("Missing native event")
        event,=[s.split() for s in trace if s.startswith(action+" ")]
        opened,results,fields=map(float,event[1:4])
        if not (0<=opened<results<fields<15 and (opened>0)==bool(hashes)):
            raise ValueError("Invalid times")
        n,label,total,sample=event[4:]
        if (n,total)!=("6","199") or len(label)!=64 or len(sample)!=64:
            raise ValueError("Incomplete result")
        fixture=(digest(source),counts,label,sample)
        if identity and identity!=fixture:raise ValueError("Content or map mismatch")
        identity=fixture
        rows.append([pos,(pos+1)//2,action,text,opened,results,fields,n,label,total,sample,hashes[0] if hashes else ""])
    return rows

if __name__=="__main__":
    command=argparse.ArgumentParser(description=__doc__)
    command.add_argument("out",type=Path)
    command.add_argument("folders",nargs=4,type=Path)
    command.add_argument("--dll",type=Path,default=Path("bin/SC2EditorCatalog.dll"))
    options=command.parse_args()
    rows=validate(options.folders,options.dll)
    with options.out.open("x",encoding="utf-8",newline="") as out:
        writer=csv.writer(out,lineterminator="\n")
        writer.writerow("position pair mode textSeconds dialogSeconds resultsSeconds fieldsSeconds count selectedSHA256 fieldsCount sampleSHA256 dllSHA256".split())
        writer.writerows(rows)
    for i,name in ((5,"Results"),(6,"Fields")):
        a,b=[median(row[i] for row in rows if row[2]==mode) for mode in ("filter","jump")]
        print(f"{name}: {a:.4f} -> {b:.4f}, {a/b:.2f}x, {100*(1-b/a):+.1f}% saved")
