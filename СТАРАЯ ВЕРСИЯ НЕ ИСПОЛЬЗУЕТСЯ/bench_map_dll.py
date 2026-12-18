"""CPU-only archive name and SHA-256 experiments on private file copies."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import gc
import hashlib
import json
from pathlib import Path
import shutil
import time
from bench_v10_profile import metrics,save,digest,utc,OUT
from bench_v10_pairs import stats
import archive_manifest
import core

def stock_names(path):
    return [entry["localPath"] for entry in json.loads(core.run([core.ARCHIVE,"inspect",path]))["entries"]
            if not entry["internal"] and entry["locale"]==0]

def native_sha(fn,path,prefix,chunk,sequential=0):
    out=c.create_string_buffer(32)
    assert fn(str(path),prefix,len(prefix),out,len(out),chunk,sequential,None)==1
    return out.raw.hex()

def file_digest(path,prefix,chunk=0):
    digest=hashlib.sha256(prefix)
    with path.open("rb") as stream:
        if not chunk:
            hashlib.file_digest(stream,lambda:digest)
        else:
            data=bytearray(chunk)
            view=memoryview(data)
            while n:=stream.readinto(data):
                digest.update(view[:n])
    return digest.hexdigest()

def validate(fn,path):
    out=c.create_string_buffer(32)
    cancel=w.LONG(1)
    assert fn(str(path),None,0,out,32,4096,0,c.byref(cancel))==-1
    assert fn(str(path),None,0,out,31,4096,0,None)==0
    assert fn(str(path),None,4,out,32,4096,0,None)==0
    assert fn(str(path),None,0,out,32,1,0,None)==0
    assert fn(str(path.with_suffix(".missing")),None,0,out,32,4096,0,None)==0
    assert fn(str(path),None,0,None,32,4096,0,None)==0
    assert native_sha(fn,path,b"x\0suffix",8192)==file_digest(path,b"x\0suffix")

def main(name,fixtures,pairs,only):
    dest=OUT/name
    dest.mkdir(parents=True)
    data=[]
    work=(Path(".work")/name).resolve()
    work.mkdir(parents=True)
    path=Path(".work/maptrial.dll").resolve()
    dll=c.CDLL(str(path))
    sha=dll.ArchiveSha256
    sha.argtypes=[w.LPCWSTR,c.c_void_p,w.DWORD,c.c_void_p,w.DWORD,w.DWORD,c.c_int,c.POINTER(w.LONG)]
    sha.restype=c.c_int
    lib=dll.EnumerateMapNames
    meta=dict(start=utc(),pairs=pairs,dll=digest(path),
              source={f:digest(f) for f in ("archive_manifest.py","archive_names.h","archive_sha.h","bench_map_dll.cpp")})
    proc=w.HANDLE(-1)
    def compare(doc,tag,baseline,candidate,expected,loops=1):
        for pair in range(pairs):
            for slot in (0,1):
                arm=slot^(pair&1)
                f=(baseline,candidate)[arm]
                gc.collect()
                before=metrics(proc)
                cpu=time.process_time()
                start=time.perf_counter()
                for _ in range(loops):
                    value=f()
                ms=(time.perf_counter()-start)*1000/loops
                cpums=(time.process_time()-cpu)*1000/loops
                after=metrics(proc)
                assert value==expected,(doc,tag,pair,arm)
                data.append(dict(scenario=doc.stem,op=tag,n=doc.stat().st_size,width=0,
                                 pair=pair,slot=slot,arm=arm,ms=ms,cpu_ms=cpums,
                                 private=after["private"],rss=after["peakRSS"],handles=after["handles"],
                                 delta_handles=after["handles"]-before["handles"],loops=loops,
                                 digest=hashlib.sha256(json.dumps(value,ensure_ascii=False).encode()).hexdigest()))
        print(doc.name,tag,pairs,flush=True)
        save(dest/"data.csv",data)
        save(dest/"summary.csv",stats(data))

    expected_files=json.loads((OUT/"environment.json").read_text("utf8"))["sources"]
    for filename in ("DustlineJunction.SC2Map","DangerZone.SC2Map"):
        doc=work/filename
        src=fixtures/filename
        before=expected_files[filename]
        assert file_digest(src,b"")==before
        shutil.copyfile(src,doc)
        assert file_digest(doc,b"")==before
        if only in ("all","manifest"):
            original=stock_names(doc)
            python=lambda:archive_manifest.names(doc)
            native=lambda:archive_manifest.names(doc,lib)
            assert original==python()==native()
            compare(doc,"manifest-py",lambda:stock_names(doc),python,original)
            compare(doc,"manifest-dll",lambda:stock_names(doc),native,original)
            compare(doc,"manifest-native-vs-py",python,native,original,20)
        if only in ("all","hash"):
            prefix=f"v5-index-3|{doc}|ruRU".encode()
            expected=core.fingerprint(doc,"ruRU")
            validate(sha,doc)
            for block in (64,256,1024,4096):
                compare(doc,f"bcrypt-{block}",lambda:core.fingerprint(doc,"ruRU"),
                        lambda:native_sha(sha,doc,prefix,block*1024),expected)
            compare(doc,"bcrypt-sequential",lambda:native_sha(sha,doc,prefix,1024*1024),
                    lambda:native_sha(sha,doc,prefix,1024*1024,1),expected)
            compare(doc,"hashlib-1m",lambda:core.fingerprint(doc,"ruRU"),
                    lambda:file_digest(doc,prefix,1024*1024),expected)
        assert file_digest(src,b"")==before==file_digest(doc,b"")
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("fixtures",type=Path)
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--only",choices=("manifest","hash","all"),default="all")
    args=p.parse_args()
    main(args.name,args.fixtures.resolve(strict=True),args.pairs,args.only)
