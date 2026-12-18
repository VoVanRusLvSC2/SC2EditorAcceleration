"""Alternate reindexing after a unique translation edit with the V5 component cache on/off."""
import argparse
import json
import os
from pathlib import Path
from statistics import median
import tempfile
import time
from unittest.mock import patch

import core
from archive import opened, read_open
from bench_visible import digest


def run(source, count):
    before=digest(source)
    rows=[]
    with tempfile.TemporaryDirectory(dir=Path(__file__).parent/".work") as temp:
        base=Path(temp).resolve()
        target=base/"components.SC2Map"
        target.mkdir()
        entries=json.loads(core.run([core.ARCHIVE,"inspect",source]))["entries"]
        with opened(source) as handle:
            for entry in entries:
                name=entry["localPath"]
                if entry["internal"] or entry["locale"] or core.kind(name,"ruRU") not in {"catalog","text","doc","trigger","layout"}:
                    continue
                path=(target/name).resolve()
                if not path.is_relative_to(target) or path==target:
                    raise ValueError("Invalid archive entry")
                path.parent.mkdir(parents=True,exist_ok=True)
                path.write_bytes(read_open(handle,name))
        text=target/"ruRU.SC2Data/LocalizedData/GameStrings.txt"
        text.parent.mkdir(parents=True,exist_ok=True)
        seed=text.read_bytes() if text.exists() else b""
        # Unique inputs rule out complete index hits. Both variants see the same directory.
        for pair in range(count+1):
            label="V5Benchmark/Translation"
            text.write_bytes(seed+f"\n{label}={pair}\n".encode())
            order=("off","on") if pair%2 else ("on","off")
            row={"order":order}
            outputs=[]
            for mode in order:
                with patch.dict(os.environ,SC2_ACCEL_COMPONENTS="1" if mode=="on" else "0"):
                    start=time.perf_counter()
                    data,key=core.build(target,"ruRU",base/mode)
                    row[mode]=(time.perf_counter()-start)*1000
                if data["labels"].get(label)!=str(pair):
                    raise ValueError("Reindex did not reflect the new translation")
                outputs.append((key,json.dumps(data,ensure_ascii=False,sort_keys=True)))
            if outputs[0]!=outputs[1]:
                raise ValueError("Changed index contents")
            if pair:
                rows.append(row)
        if digest(source)!=before:
            raise ValueError("Source changed during benchmark")
        return dict(map=source.name,sha256=before,rows=len(data["rows"]),samplesMs=rows,
                    pairedWins=sum(r["on"]<r["off"] for r in rows),
                    offMs=median(r["off"] for r in rows),onMs=median(r["on"] for r in rows),
                    pairedSavingMs=median(r["off"]-r["on"] for r in rows),
                    pairedSavingPercent=median(100*(1-r["on"]/r["off"]) for r in rows),
                    sameResults=True,sourcePreserved=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pairs",type=int,choices=range(1,101),default=10)
    parser.add_argument("maps",type=Path,nargs="+")
    args=parser.parse_args()
    print(json.dumps([run(p.resolve(strict=True),args.pairs) for p in args.maps],indent=2))
