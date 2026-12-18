"""Separate cost of direct labels, root keys, branch keys and recent full paths."""
from bench_v10_pairs import run_pairs
from bench_v10_profile import digest, OUT
from pathlib import Path
import json

def variant(mask):
    stem=f"tree{mask:04x}"
    binary=Path(".work")/(stem+".exe")
    matched=False
    for log in (OUT/"tree-builds").glob(stem+"-*.json"):
        build=json.loads(log.read_text("utf8"))
        if build["files"][binary.name]==digest(binary):
            assert len(build["tests"])==2 and all(r["passed"] for r in build["tests"])
            matched=True
    assert matched
    return binary,{}

if __name__=="__main__":
    shapes=[("access",1000,100),("sorted",5000,100),("deep",20000,100),
            ("access",50000,100),("mixed",20000,1000),("paintSort",50000,500)]
    for i,(tag,a,b) in enumerate([("root",1,3),("branch",3,7),("recent",7,15),("recentOnly",1,9)]):
        run_pairs("path-"+tag,[variant(a),variant(b)],shapes,7,start=i%2)
