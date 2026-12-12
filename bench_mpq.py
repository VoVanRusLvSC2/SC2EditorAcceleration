"""Isolated StormLib microbenchmark with a unique, replaceable test copy."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import tempfile
import shutil
import time
from unittest.mock import patch

import archive
import core
from counters import snapshot


def fingerprint(result):
    return hashlib.sha256(json.dumps(result,sort_keys=True).encode()).hexdigest()


def measure(source, out, pairs=5):
    out.mkdir(parents=True,exist_ok=False)
    initial = hashlib.sha256(source.read_bytes()).hexdigest()
    results = []
    with tempfile.TemporaryDirectory(dir=out) as folder:
        path = Path(folder)/source.name
        shutil.copyfile(source,path)
        lib = archive.library()
        op = lib.SFileOpenArchive
        read = archive.read_open
        reference = None
        try:
            for i in range(pairs):
                modes = ["original","serial","thread"]
                for mode in modes if i%2==0 else reversed(modes):
                    opened, components = [], {}
                    def counted(*args):
                        start = time.perf_counter()
                        try:
                            return op(*args)
                        finally:
                            opened.append(time.perf_counter()-start)
                    def checked(handle, name):
                        data = read(handle, name)
                        components[name] = hashlib.sha256(data).hexdigest()
                        return data
                    record = {"pair":i+1, "mode":mode}
                    results.append(record)
                    with patch.dict(os.environ,SC2_ACCEL_MPQ=mode), patch.object(
                        lib,"SFileOpenArchive",counted), patch.object(archive,"read_open",checked):
                        start = time.perf_counter()
                        result,key = core.build(path,"ruRU",Path(folder)/f"{mode}-{i}")
                        record.update(seconds=time.perf_counter()-start, opens=len(opened),
                                      openSumSeconds=sum(opened), rows=len(result["rows"]),
                                      workingMiB=snapshot(os.getpid())["workingSetMiB"],
                                      index=fingerprint(result), bytes=fingerprint(components))
                    identity = (record["index"],record["bytes"],key)
                    if reference is None:
                        reference = identity
                    if reference != identity:
                        raise ValueError("Index or component mismatch")
                    moved = path.with_suffix(".tmp")
                    path.rename(moved)
                    moved.rename(path)
                    record["verified"] = True
        except Exception as error:
            record["error"] = str(error)
            raise
        finally:
            unchanged = initial == hashlib.sha256(source.read_bytes()).hexdigest()
            (out/"results.json").write_text(json.dumps({"sha256":initial,"unchanged":unchanged,
                                                        "runs":results},indent=2),"utf8")
            if not unchanged:
                raise RuntimeError("Source changed")


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("map",type=Path)
    parser.add_argument("out",type=Path)
    args = parser.parse_args()
    measure(args.map.resolve(strict=True),args.out.resolve())
