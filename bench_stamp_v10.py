"""Compare archive identity and watcher paths on local file and missing dependency."""
from pathlib import Path
import ctypes as c
from ctypes import wintypes as w
import gc
import hashlib
import shutil
import time
import json
import os

from bench_v10_profile import metrics, save, OUT, digest, utc
from bench_v10_pairs import stats
from archive_identity import identity
from model_catalog import source_stamp

def main():
    dest=OUT/"stamp-native"
    dest.mkdir()
    dll=Path(".work/maptrial.dll").resolve()
    lib=c.CDLL(str(dll))
    impl=lib.LocalArchiveStamp
    array=c.c_uint64*7
    impl.argtypes=[w.LPCWSTR,c.POINTER(c.c_uint64),w.DWORD]
    impl.restype=c.c_int
    def raw(path):
        values=array()
        status=impl(str(path),values,7)
        if status<0:return None
        if status!=1:raise ValueError(path)
        return values
    def record(path):
        v=raw(path)
        return None if v is None else (v[0],bytes(v)[8:24],v[3],v[4],v[5],v[6])
    def watch(path):
        v=raw(path)
        if v is None:return None
        return (v[0]&0xffffffff,v[1]|(v[2]<<64),v[3],
                (v[4]-116444736000000000)*100,(v[5]-116444736000000000)*100,v[6])
    def combined(path):return source_stamp(path),identity(path)
    def single(path):
        v=record(path)
        if v is None:return None,None
        return ((v[0]&0xffffffff,int.from_bytes(v[1],"little"),v[2],
                 (v[3]-116444736000000000)*100,(v[4]-116444736000000000)*100,v[5]),v)
    def assert_rejection(path):
        assert impl(path,None,7)==0
        assert impl(path,array(),1)==0
    assert_rejection(None)
    assert_rejection(str(Path(".work").resolve()))
    assert impl(str(Path(".work").resolve()),array(),7)==0
    assert impl("relative.sc2map",array(),7)==0
    report=[]
    meta=dict(start=utc(),dll=digest(dll),header=digest("archive_stamp.h"))
    folder=Path(".work/map-lite").resolve()
    tests=[("disk",folder/"DangerZone.SC2Map"),("small",folder/"DustlineJunction.SC2Map"),
           ("missing",folder/"absent.SC2Mod")]
    for case,path in tests:
        for name,a,b in (("identity",identity,record),("watch",source_stamp,watch),("both",combined,single)):
            expected=a(path)
            assert b(path)==expected,(path,name,b(path),expected)
            for pair in range(7):
                for slot in (0,1):
                    arm=slot^(pair&1)
                    fn=(a,b)[arm]
                    gc.collect()
                    t0=time.process_time()
                    start=time.perf_counter()
                    for i in range(128):
                        got=fn(path)
                        assert got==expected
                    wall=1000*(time.perf_counter()-start)
                    cpu=1000*(time.process_time()-t0)
                    mem=metrics(w.HANDLE(-1))
                    report.append(dict(pair=pair,slot=slot,arm=arm,n=128,width=0,scenario=case,op=name,ms=wall,
                                       cpu_ms=cpu,private=mem["private"],rss=mem["peakRSS"],handles=mem["handles"]))
            save(dest/"data.csv",report)
            save(dest/"summary.csv",stats(report))
            print(case,name,flush=True)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    main()
