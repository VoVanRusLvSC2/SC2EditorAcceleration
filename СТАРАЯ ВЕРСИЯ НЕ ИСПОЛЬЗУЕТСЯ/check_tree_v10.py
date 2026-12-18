"""Build the common-control stress test and standalone trial executable."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import subprocess as sp
from bench_v10_profile import OUT, digest, utc

def build(mask,grid=None):
    assert 0<=mask<=33554431
    target=OUT/"tree-builds"
    target.mkdir(exist_ok=True,parents=True)
    env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_CATALOG_","SC2_ACCEL_"))}
    name=f"tree{mask:04x}" if grid is None else f"grid{grid}"
    if grid is not None and mask!=1808447:
        name=f"palette{mask}g{grid}"
    extra=[] if grid is None else [str(grid)]
    info=dict(mask=mask, grid=grid, start=utc(), files={}, tests=[])
    for source in ("catalog_controls.h","catalog_grid.h","catalog_rows.h","bench_v10_catalog.h","catalog_observation.h","catalog_blocks.h","catalog_paths.h","catalog_lookup.h","test_catalog.cpp",
                   "test_paths_v10.h","test_observation_v10.h","test_rows_v10.h","bench_v10_tree.cpp","bench_v9_controls.cpp","compile-v10.cmd"):
        info["files"][source]=digest(source)
    for cpp,exe in [("test_catalog.cpp",name+"test"),("bench_v10_tree.cpp",name)]:
        sp.run([str(Path("compile-v10.cmd").resolve()),".",cpp,exe,str(mask),*extra],
               check=True,timeout=100,env=env)
        path=Path(".work")/(exe+".exe")
        info["files"][path.name]=digest(path)
        if exe.endswith("test"):
            for parallel in ("0","1"):
                sp.run([path],check=True,timeout=90,env=dict(env,SC2_ACCEL_PARALLEL_CATALOG=parallel))
                info["tests"].append(dict(parallel=parallel,passed=True))
                print(mask,parallel,"passed",flush=True)
    info.update(end=utc())
    identity=hashlib.sha256(json.dumps(info["files"],sort_keys=True).encode()).hexdigest()[:12]
    (target/(name+"-"+identity+".json")).write_text(json.dumps(info,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("masks",type=int,nargs="+")
    p.add_argument("--grid",action="store_true")
    args=p.parse_args()
    for choice in args.masks:
        if args.grid:
            build(1808447,choice)
        else:
            build(choice)
