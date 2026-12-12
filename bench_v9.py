"""V9 CPU-only comparisons on immutable strings, real Win32 metadata and test copies.
Usage: py -3.11 bench_v9.py V8-folder fixtures-folder --pairs 7
"""
from pathlib import Path
import argparse, csv, ctypes as ct, hashlib, importlib.util, json, os, sys, time, gc, shutil
import statistics as stats
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import tempfile
import xml.etree.ElementTree as ET
import native
import core
from counters import snapshot
import model_catalog
import catalog_launch
ROOT=Path(__file__).resolve().parent
def load_file(folder,name):
    spec=importlib.util.spec_from_file_location('reference_'+name,folder/(name+'.py'))
    m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m);return m
def rss():
    s=snapshot(os.getpid())
    return round(s['workingSetMiB']*1048576)
def bench(op,n,a,b,check=lambda a,b:a==b,rounds=1):
    for i in range(args.pairs):
        values={}
        records=[]
        for arm in [0,1][::(-1 if i%2 else 1)]:
            fn=(a,b)[arm]
            gc.collect()
            startmem=rss()
            t=time.perf_counter_ns()
            for _ in range(rounds): value=fn()
            elapsed=(time.perf_counter_ns()-t)/1e6/rounds
            mem=rss()
            records.append([op,n,i,arm,elapsed,mem,mem-startmem])
            values[arm]=value
            del value
        assert check(values[0],values[1]),(op,n,i)
        out.writerows(records)
        dest.flush()
        del values
    print(op,n,flush=True)
def matches(collection):
    return [bytes(index.find(["rare"],1)) for index in collection]
def dataset(n):
    native.NARROW_MIN=native.LONGEST_MIN=1
    rows=[f"model data assets/units/terran/{'rare' if i%31==0 else 'standard'}/юнит_{i:06d}.m3 anim_{i%127}" for i in range(n)]
    groups=[list(range(k,n,step)) for k,step in [(0,2),(1,3),(1,5),(0,3),(0,7)]]
    def duplicate():
        return [v8.SearchIndex(rows)]+[v8.SearchIndex([rows[i] for i in g]) for g in groups]
    def shared():
        pool=native.SearchIndex(rows)
        return [pool]+[pool.subset(g) for g in groups]
    def parallel():
        with ThreadPoolExecutor(3) as executor:
            return [v8.SearchIndex(rows)]+list(executor.map(lambda g:v8.SearchIndex([rows[i] for i in g]),groups))
    def same(a,b):return matches(a)==matches(b)
    bench("pool",n,duplicate,shared,same)
    bench("prepare_parallel",n,duplicate,parallel,same)
    base=v8.SearchIndex(rows)
    candidate=native.SearchIndex(rows)
    def queries(obj,steps,workers=1):
        return [obj.find(q,workers) for q in steps]
    steps=[["rare"],["rare","юнит_0"],["rare","юнит_00"],["rare","юнит_001"]]
    native.LONGEST=False
    def narrow(active):
        candidate._previous=None
        native.NARROW=active
        return queries(candidate,steps)
    bench("narrow",n,lambda:narrow(False),lambda:narrow(True),rounds=3)
    native.NARROW=False
    many=[["data","assets","unit","rare"],["anim","юнит","юнит_002"],["model","units","never_present"]]
    def order(active):
        native.LONGEST=active
        return queries(candidate,many)
    bench("longest",n,lambda:order(False),lambda:order(True),rounds=3)
    native.LONGEST=False
    for workers in (1,2,4,8,16):
        batch=[["assets","rare"],["anim_52"],["model","terran","юнит_001"]]
        bench("threads"+str(workers),n,lambda:queries(base,batch,1),
              lambda:queries(candidate,batch,workers),rounds=3)
    def stale():
        try:
            candidate.find(["assets","rare"],1,cancelled=lambda:True)
        except InterruptedError:return True
        return False
    bench("cancel",n,lambda:bool(base.find(["assets","rare"],1)),stale,rounds=5)
    native.NARROW=native.LONGEST=True
    native.NARROW_MIN,native.LONGEST_MIN=20000,50000

def integrated(n):
    rows=[f"model unit {i:06d} assets/units/{'rare' if i%31==0 else 'standard'}/юнит.m3" for i in range(n)]
    positions=list(range(1,n,2))
    before=v8.SearchIndex(rows)
    candidate=native.SearchIndex(rows)
    oldgroup=v8.SearchIndex([rows[i] for i in positions])
    newgroup=candidate.subset(positions)
    typed=[["rare"],["rare","unit"],["rare","unit","00"],["rare","unit","001"]]
    refined=[["unit","assets","rare"],["unit","not_in_any_record"],["assets","model","юнит.m3","rare"]]
    def queries(obj,steps,active):
        if active:
            obj._previous=None
            return [obj.find(q,cancelled=lambda:False) for q in steps]
        return [obj.find(q) for q in steps]
    for name,left,right,steps in (("typed",before,candidate,typed),("multi",before,candidate,refined),
                                  ("group",oldgroup,newgroup,typed)):
        bench("real_"+name,n,lambda:queries(left,steps,False),lambda:queries(right,steps,True),rounds=6)

def prepare(fixtures,work):
    src=fixtures/"DustlineJunction.SC2Map"
    exe=core.GAME/"Support64/SC2Editor_x64.exe"
    def old_stamp(path):
        st=path.stat()
        if path.is_dir():return core.fingerprint(path,"ruRU")
        return (st.st_dev,st.st_ino,st.st_size,st.st_mtime_ns,st.st_ctime_ns,model_catalog.change_time(path))
    model_catalog.change_time(src)
    bench("stamp",1000,lambda:[old_stamp(src) for _ in range(1000)],
          lambda:[model_catalog.source_stamp(src) for _ in range(1000)])
    if exe.is_file():
        def verify():return catalog_launch.compatibility(exe)
        assert verify()=="compatible"
        def preread():
            with exe.open("rb") as stream:
                while stream.read(1024*1024):pass
            return verify()
        bench("preread_total",1,verify,preread)
    big=fixtures/"DangerZone.SC2Map"
    for src in [src,big]:
        doc=work/src.name
        shutil.copyfile(src,doc)
        def digest():
            return core.fingerprint(doc,"ruRU")
        def verify_copy():
            with doc.open("rb") as stream:
                return hashlib.file_digest(stream,"sha256").hexdigest()
        def serial():
            return digest(),verify_copy()
        def early():
            # Only overlap with independent read work. This models contention,
            # it does not measure Galaxy Editor's actual load time.
            with ThreadPoolExecutor(1) as pool:
                f=pool.submit(digest)
                other=verify_copy()
                return f.result(),other
        bench("early_io",src.stat().st_size,serial,early)
        assert verify_copy()==hashlib.sha256(src.read_bytes()).hexdigest()
def xml():
    dll=ct.CDLL(str(ROOT/".work/bench_v9_xml.dll"))
    fn=dll.TestXmlIds
    fn.argtypes=[ct.c_char_p,ct.c_uint,ct.c_int,ct.c_void_p,ct.c_uint]
    fn.restype=ct.c_int
    for dialect,(tag,item,key) in enumerate([("Catalog","CUnit","id"),("Desc","Frame","name"),("TriggerData","Element","Id")]):
        def stock():
            return [x.get(key) for x in ET.fromstring(blob).iter() if x.get(key) is not None]
        def proto():
            out=ct.create_unicode_buffer(len(blob))
            used=fn(blob,len(blob),dialect,out,len(blob))
            if used<0:return stock()
            return ct.wstring_at(out,used).split("\0")[:-1]
        for n in (1000,5000,20000,50000):
            blob=(f"<{tag}>"+''.join(f'<{item} {key}="Имя&amp;{i}"><Label value="ABC"/></{item}>' for i in range(n))+f"</{tag}>").encode()
            bench("xml_"+tag,n,stock,proto)
        blob=b'<Other name="fallback"/>'
        assert proto()==stock()
        blob=b'<!DOCTYPE catalog><Catalog/>'
        buf=ct.create_unicode_buffer(50)
        assert fn(blob,len(blob),dialect,buf,50)<0
def index_test(fixtures,work):
    # Measure real saved-index builds from private copies. The independent
    # foreground task hashes a copy, not a graphics- or editor-ready signal.
    old=load_file(args.reference,"core")
    for name in ("DustlineJunction","DangerZone"):
        original=fixtures/(name+".SC2Map")
        doc=work/original.name
        before=hashlib.sha256(original.read_bytes()).digest()
        shutil.copyfile(original,doc)
        cache=work/"cache"
        def index(cls):
            from unittest.mock import patch
            with patch.dict(sys.modules,native=v8 if cls is old.Library else native):
                x=cls(doc,cache=cache,game_cache=cache)
                return len(x.rows),{group:x.search("a",group) for group in x.groups}
        reference=index(old.Library)
        assert reference==index(core.Library)
        bench("saved_"+name,reference[0],lambda:index(old.Library),lambda:index(core.Library))
        def timed(early):
            t=time.perf_counter()
            def reader():
                with doc.open("rb") as f: digest=hashlib.file_digest(f,"sha256").digest()
                assert digest==before
                return time.perf_counter()-t
            def prepare():
                result=index(core.Library)
                assert result==reference
                return time.perf_counter()-t
            with ThreadPoolExecutor(1) as pool:
                if early:
                    future=pool.submit(prepare)
                    r=reader()
                    ready=future.result()
                else:
                    r=reader()
                    ready=prepare()
            return r,ready
        for i in range(args.pairs):
            for arm in [0,1][::(-1 if i%2 else 1)]:
                r,ready=timed(arm)
                for key,val in (("read_",r),("index_",ready)):
                    out.writerow([key+name,reference[0],i,arm,val*1000,rss(),0])
                dest.flush()
        assert hashlib.sha256(original.read_bytes()).digest()==before
def tk_test():
    from bench_picker_dispatch import launch
    def one(folder):
        return launch(folder)
    for i in range(args.pairs):
        for arm in [0,1][::(-1 if i%2 else 1)]:
            rows=one((args.reference,ROOT)[arm])
            out.writerow(["dispatch",16291,i,arm,stats.median(x["ms"] for x in rows),0,0])
            dest.flush()
            with (args.output.with_suffix(".dispatch.jsonl")).open('a',encoding='utf8') as f:
                print(json.dumps(dict(pair=i,arm=arm,results=rows)),file=f)
if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("reference",type=lambda s:Path(s).resolve(strict=True))
    p.add_argument("fixtures",type=lambda s:Path(s).resolve(strict=True))
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--part",choices=("search","io","tk","xml","saved","final","all"),default="all")
    p.add_argument("--output",type=Path,default=ROOT/".work/bench9.csv")
    args=p.parse_args()
    args.output.parent.mkdir(exist_ok=True,parents=True)
    v8=load_file(args.reference,"native")
    assert not hasattr(v8.lib,'SearchRowsSubset') and native._subset
    with args.output.open("x",encoding="utf8",newline="") as dest:
        out=csv.writer(dest)
        out.writerow(["op","n","pair","arm","ms","private","delta"])
        if args.part in ("final","all"):
            for n in (1000,5000,20000,50000): integrated(n)
        if args.part in ("search","all"):
            for n in (1000,5000,20000,50000): dataset(n)
        if args.part in ("io","all"):
            with tempfile.TemporaryDirectory(dir=ROOT/".work") as d:prepare(args.fixtures,Path(d))
        if args.part in ("tk","all"):tk_test()
        if args.part in ("xml","all"):xml()
        if args.part in ("saved","all"):
            with tempfile.TemporaryDirectory(dir=ROOT/".work") as d:index_test(args.fixtures,Path(d))
