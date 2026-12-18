"""Verify the real lifetime of one cached SHA-256 on an unchanged, owned local copy."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile
import time
from unittest.mock import patch
from bench_v10_profile import utc,OUT,digest

def verify(args):
    build=args.target.resolve(strict=True)
    sys.path.insert(0,str(build))
    import launch_cache as cache,core,native
    assert Path(cache.__file__).resolve().parent==build and native.DLL.resolve().parent.parent==build
    assert cache._TTL==240
    folder=OUT/args.name
    folder.mkdir(parents=True)
    src=args.copy.resolve(strict=True)
    signature=digest(src)
    data=dict(start=utc(),source=signature,dll=digest(native.DLL),ttl=cache._TTL,events=[])
    with tempfile.TemporaryDirectory(dir=Path(".work").resolve()) as tmp:
        doc=Path(tmp)/"Подтверждённая копия.SC2Map"
        shutil.copyfile(src,doc)
        assert digest(doc)==signature
        want=core.fingerprint(doc,"ruRU")
        deadline=time.monotonic()+1
        while not cache._before_read(doc):
            if time.monotonic()>deadline:raise RuntimeError("Not eligible for local archive reuse")
            time.sleep(.005)
        with patch.object(core,"fingerprint",wraps=core.fingerprint) as read:
            start=time.monotonic()
            for at,calls in [(0,1),(1,1),(120,1),(238,1),(241,2),(242,2)]:
                time.sleep(max(0,start+at-time.monotonic()))
                assert cache.index_key(doc,"ruRU")==want
                data["events"].append(dict(elapsed=time.monotonic()-start,reads=read.call_count))
                (folder/"meta.json").write_text(json.dumps(data,indent=2),"utf8")
                assert read.call_count==calls
        assert digest(doc)==signature==digest(src)
    data["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(data,indent=2),"utf8")
    print("Confirmed",data["events"],flush=True)
if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("target",type=Path)
    p.add_argument("copy",type=Path)
    verify(p.parse_args())
