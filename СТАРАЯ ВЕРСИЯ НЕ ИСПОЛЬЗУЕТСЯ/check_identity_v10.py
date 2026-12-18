"""Stress in-place updates that preserve LastWriteTime, and same-name replacements."""
from pathlib import Path
import tempfile
import hashlib
import os
import json
from time import perf_counter
from unittest.mock import patch

import launch_cache as cache
import archive_identity
import core
from bench_v10_profile import utc,OUT

def verify(total):
    results=[]
    for mode in ("rewrite","replace"):
        start=perf_counter()
        before=utc()
        same=0
        hits=0
        with tempfile.TemporaryDirectory(dir=".work") as d,patch.object(cache,"_warm",None):
            root=Path(d).resolve()
            path=root/"Пример.SC2Map"
            path.write_bytes(b"00000000")
            replacement=root/"saving.SC2Map"
            target=path if mode=="rewrite" else replacement
            stat=path.stat()
            prior=archive_identity.identity(path)
            with patch.object(core,"fingerprint",wraps=core.fingerprint) as fingerprint:
                for i in range(1,total+1):
                    payload=f"{i:08d}".encode()
                    target.write_bytes(payload)
                    os.utime(target,ns=(stat.st_atime_ns,stat.st_mtime_ns))
                    if target!=path:
                        os.replace(target,path)
                    value=archive_identity.identity(path)
                    same+=int(value==prior)
                    prior=value
                    expected=hashlib.sha256(f"v5-index-3|{path}|ruRU".encode()+payload).hexdigest()
                    for _ in range(2):
                        previous=fingerprint.call_count
                        assert cache.index_key(path,"ruRU")==expected,(mode,i)
                        hits+=int(previous==fingerprint.call_count)
        results.append(dict(mode=mode,start=before,end=utc(),iterations=total,
                            same_metadata=same,checks=total*2,hits=hits,errors=0,
                            ms=1000*(perf_counter()-start)))
    return results

if __name__=="__main__":
    data=verify(512)
    print(data)
    (OUT/"identity-rapid.json").write_text(json.dumps(data,indent=2),"utf8")
