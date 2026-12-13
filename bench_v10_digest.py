"""Read-only SHA-256 alternatives. Same prefix and exact digest as core.fingerprint."""
import argparse
from ctypes import wintypes as w
import ctypes as c
import hashlib
import json
import mmap
from pathlib import Path
import time
from bench_v10_profile import OUT,digest,metrics,save,utc
from bench_v10_pairs import stats
from bench_v10_xml_input import MAPS
import core

dll=c.WinDLL("bcrypt")
P=c.c_void_p
U=c.c_ulong
def bind(name,*args):
    fn=getattr(dll,"BCrypt"+name)
    fn.argtypes=args
    fn.restype=c.c_long
    def invoke(*args):
        result=fn(*args)
        if result<0:raise OSError(hex(result & 0xffffffff))
    return invoke
open_algo=bind("OpenAlgorithmProvider",P,w.LPCWSTR,w.LPCWSTR,U)
close_algo=bind("CloseAlgorithmProvider",P,U)
create=bind("CreateHash",P,P,P,U,P,U,U)
update=bind("HashData",P,P,U,U)
finish=bind("FinishHash",P,P,U,U)
close=bind("DestroyHash",P)

def cng(src,prefix):
    alg=P()
    open_algo(c.byref(alg),"SHA256",None,0)
    try:
        obj=P()
        create(alg,c.byref(obj),None,0,None,0,0)
        try:
            update(obj,prefix,len(prefix),0)
            buf=c.create_string_buffer(256*1024)
            while n:=src.readinto(buf):
                update(obj,buf,n,0)
            result=c.create_string_buffer(32)
            finish(obj,result,32,0)
            return result.raw.hex()
        finally:close(obj)
    finally:close_algo(alg,0)

def trial(path,policy):
    if policy=="base":return core.fingerprint(path,"ruRU")
    prefix=f"v5-index-3|{path}|ruRU".encode()
    assert path.is_file()
    with path.open("rb") as src:
        if policy=="cng":return cng(src,prefix)
        obj=hashlib.sha256(prefix)
        if policy=="map":
            with mmap.mmap(src.fileno(),0,access=mmap.ACCESS_READ) as data:
                obj.update(data)
        else:
            buf=bytearray(int(policy)*1024)
            view=memoryview(buf)
            while n:=src.readinto(buf):
                obj.update(view[:n])
        return obj.hexdigest()

def measure(dest,args):
    dest.mkdir(parents=True)
    data=[]
    meta=dict(start=utc(),pairs=args.pairs,reverse=args.reverse,policies=args.policies,
              source=digest("core.py"),test=digest(__file__))
    for path in MAPS:
        sha=digest(path)
        key=trial(path,"base")
        for policy in args.policies:
            for pair in range(args.pairs):
                for slot in (0,1):
                    arm=slot^((pair+int(args.reverse))&1)
                    mode=policy if arm else "base"
                    cpu=time.process_time()
                    start=time.perf_counter()
                    value=trial(path,mode)
                    ms=1000*(time.perf_counter()-start)
                    cpu_ms=1000*(time.process_time()-cpu)
                    assert value==key
                    m=metrics(w.HANDLE(-1))
                    data.append(dict(scenario=path.stem,op=policy,n=path.stat().st_size,width=0,
                                pair=pair,slot=slot,arm=arm,ms=ms,cpu_ms=cpu_ms,
                                private=m["private"],rss=m["peakRSS"],handles=m["handles"]))
            save(dest/"data.csv",data)
            save(dest/"summary.csv",stats(data))
            print(path.stem,policy,flush=True)
        assert sha==digest(path)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("--policies",nargs="+",default=["64","1024","map","cng"])
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--reverse",action="store_true")
    args=p.parse_args()
    measure(OUT/args.name,args)
