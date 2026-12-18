"""Crossover trials on native controls. Requires a standalone harness per arm."""
import argparse
import csv
import io
import json
import math
import os
from collections import defaultdict
from pathlib import Path
from statistics import median
from bench_v10_profile import OUT, digest, run, save, utc

def p95(items):
    return sorted(items)[math.ceil(.95*len(items))-1]

def stats(rows):
    by=defaultdict(lambda:defaultdict(list))
    for row in rows:
        key=tuple(row[k] for k in ("scenario","op","n","width"))
        by[key][int(row["pair"]),int(row["arm"])].append(row)
    result=[]
    for (scenario,op,n,width),groups in sorted(by.items()):
        pairs=sorted({i for i,arm in groups if (i,1-arm) in groups})
        if not pairs:
            continue
        def values(arm,name):
            return [float(r[name]) for i in pairs for r in groups[i,arm]]
        def per(arm,name):
            return [median(float(r[name]) for r in groups[i,arm]) for i in pairs]
        a,b=per(0,"ms"),per(1,"ms")
        delta=[x-y for x,y in zip(a,b)]
        pct=[100*(x-y)/x for x,y in zip(a,b) if x>0]
        record=dict(scenario=scenario,op=op,n=n,width=width,pairs=len(pairs),events=len(values(0,"ms")),
                    a_ms=median(a),b_ms=median(b),ms_saved=median(delta),wins=sum(d>0 for d in delta),
                    saved_pct=round(median(pct),3) if pct else None,
                    mad_ms=median(abs(d-median(delta)) for d in delta),
                    min_saved=min(delta),max_saved=max(delta),a_p95=p95(values(0,"ms")),b_p95=p95(values(1,"ms")))
        for key in ("cpu_ms","cycles","allocations","bytes","private","rss","handles","gui",
                    "parent","sibling","child","text","state","writes","inserts","hits","misses"):
            if key not in rows[0]:
                continue
            for arm,prefix in enumerate(("a_", "b_")):
                record[prefix+key]=median(per(arm,key))
        result.append(record)
    return result

def combined(records):
    # Exclude validation loops and memory probes from the combined action.
    operations={
        "fill":({"fill","filter","show","firstPage"},"firstPage","catalogToPage"),
        "cold":({"cold","sameObject","switchObject","returnObject","singleEdit",
                 "bulkEdit","sortAndMeasure","theme"},"theme","dataTotal"),
        "hiddenFill":({"hiddenFill","reveal","openGroup","return","removeSet",
                       "joined","replace","reopen","release"},"release","paletteTotal"),
    }
    components,last,name=operations.get(records[0]["op"],({"build","sort","probe","first"},"first","buildToFirst"))
    sums=dict.fromkeys(("ms","cpu_ms","cycles","allocations","bytes","parent","sibling","child",
                        "text","state","writes","inserts"),0)
    for row in records:
        if row["op"] not in components:
            continue
        for key in sums:
            sums[key]+=float(row[key])
        if row["op"]==last:
            yield {**row,**sums,"op":name}

def run_pairs(name, variants, scenarios, pairs, count=False, warmups=0, start=0):
    dest=OUT/name
    dest.mkdir(exist_ok=True,parents=True)
    metadata=dict(start=utc(),scenarios=scenarios,pairs=pairs,count=count,warmups=warmups,
                  variants=[dict(binary=exe.name,sha256=digest(exe),options=options) for exe,options in variants])
    if (dest/"runs.csv").exists():
        raise FileExistsError(dest)
    (dest/"meta.json").write_text(json.dumps(metadata,indent=2),"utf8")
    runs=[]
    trials=[]
    for pair in range(-warmups,pairs):
        for slot_case in range(len(scenarios)):
            scenario,n,width=scenarios[(slot_case+pair)%len(scenarios)]
            keys=None
            for slot in (0,1):
                arm=slot^((pair+start)&1)
                exe,options=variants[arm]
                env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_CATALOG_","SC2_ACCEL_"))}
                env.update(options)
                assert digest(exe)==metadata["variants"][arm]["sha256"]
                native=options.get("SC2_ACCEL_TEST_NATIVE","0")
                output,meta=run([exe,scenario,str(n),str(width),"1",str(int(count)),native],env)
                rows=list(csv.DictReader(io.StringIO(output)))
                assert rows and rows[-1]["op"]=="destroyed"
                identity=[(r["op"],r["sequence"],r["hash"]) for r in rows]
                if keys is not None and keys!=identity:
                    raise RuntimeError(f"Result mismatch {scenario} {n} {pair}")
                keys=identity
                print(name,pair,scenario,n,width,arm,round(meta["wall_ms"]),flush=True)
                runs.append(dict(pair=pair,slot=slot,arm=arm,scenario=scenario,n=n,width=width,**meta))
                save(dest/"runs.csv",runs)
                if pair>=0:
                    for row in rows+list(combined(rows)):
                        row.update(pair=pair,arm=arm,slot=slot)
                        trials.append(row)
                    with (dest/"data.csv").open("a",encoding="utf-8",newline="") as stream:
                        writer=csv.DictWriter(stream,fieldnames=list(trials[0]))
                        if stream.tell()==0: writer.writeheader()
                        writer.writerows(r for r in trials if r["pair"]==pair and r["arm"]==arm
                                         and r["scenario"]==scenario and int(r["n"])==n and int(r["width"])==width)
        if pair>=0:
            save(dest/"summary.csv",stats(trials))
    metadata["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(metadata,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("cases",nargs="+",help="scenario:n:width")
    p.add_argument("--a",default="tree9")
    p.add_argument("--b",default="tree9")
    p.add_argument("--eager",action="store_true",help="turn off deferred labels on arm B")
    p.add_argument("--native-reference",action="store_true")
    p.add_argument("--message-loop",action="store_true")
    p.add_argument("--workers",nargs=2,type=int,choices=(0,1))
    p.add_argument("--filter-modes",nargs=2,type=int)
    p.add_argument("--redraw",action="store_true")
    p.add_argument("--clear-probe",action="store_true")
    p.add_argument("--no-buffer",action="store_true")
    p.add_argument("--count",action="store_true")
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--warmups",type=int,default=0)
    p.add_argument("--reverse",action="store_true")
    args=p.parse_args()
    cases=[(s,int(n),int(width)) for s,n,width in (x.split(":") for x in args.cases)]
    assert len(set(cases))==len(cases)
    options={"SC2_ACCEL_DEFER_MODULES":"0"} if args.eager else {}
    if args.no_buffer:
        options["SC2_ACCEL_BUFFERED"]="0"
    if args.redraw:
        assert all(s=="owned" for s,n,width in cases)
        options["SC2_ACCEL_TEST_REDRAW"]="1"
    before={"SC2_ACCEL_TEST_NATIVE":"1"} if args.native_reference else {}
    if args.workers:
        before["SC2_ACCEL_PARALLEL_CATALOG"]=str(args.workers[0])
        options["SC2_ACCEL_PARALLEL_CATALOG"]=str(args.workers[1])
    if args.filter_modes:
        assert all(s=="typing" for s,n,width in cases)
        before["SC2_ACCEL_TEST_FILTER"]=str(args.filter_modes[0])
        options["SC2_ACCEL_TEST_FILTER"]=str(args.filter_modes[1])
    if args.clear_probe:
        assert all(s in ("paint","paintSort","owned") for s,n,width in cases)
        before["SC2_ACCEL_TEST_CLEAR"]="0"
        options["SC2_ACCEL_TEST_CLEAR"]="1"
    if args.message_loop:
        assert not args.native_reference
        before["SC2_ACCEL_TEST_MESSAGE"]="1"
        options["SC2_ACCEL_TEST_MESSAGE"]="1"
    run_pairs(args.name, [(Path(".work")/(args.a+".exe"),before),
                          (Path(".work")/(args.b+".exe"),options)],
              cases,args.pairs,args.count,args.warmups,int(args.reverse))
