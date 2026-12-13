"""Compare complete saved-document records against the Python reference."""
import argparse
from collections import defaultdict
import ctypes as c
from ctypes import wintypes as w
import gc
import json
import os
from pathlib import Path
import time
from unittest.mock import patch
from bench_v10_profile import OUT, digest, metrics, save, utc
from bench_v10_pairs import stats
from bench_v10_xml_input import MAPS, components
import core
import native
from test_xml_v10 import DATA, TRIGGER, LAYOUT, make_layout, make_data, make_graph, native_rows

def verify(dest,amount):
    meta=dict(start=utc(),runs=amount,source=digest("xml_records.h"),
              dll=digest(native.DLL),code=digest("core.py"))
    rows=[]
    def compare(case,name,blob,step):
        expected,_,_,errors=core.parse_component(name,blob,"ruRU")
        assert not errors
        actual=native_rows(name,blob)
        rows.append(dict(case=case,step=step,bytes=len(blob),records=len(expected),
                         status="unsupported" if actual is None else "equal" if actual==expected else "different"))
        if actual!=expected:
            save(dest/"differential.csv",rows)
            raise AssertionError((case,step,rows[-1]))
    for doc in MAPS:
        before=digest(doc)
        for i,(category,name,blob) in enumerate(components(doc)):
            if category in ("trigger","catalog","layout"):
                compare(doc.stem+"-"+category,name,blob,i)
        assert before==digest(doc)
    for i in range(amount):
        compare("synthetic-catalog",DATA,make_data(i),i)
        compare("synthetic-trigger",TRIGGER,make_graph(i),i)
        compare("synthetic-layout",LAYOUT,make_layout(i),i)
    save(dest/"differential.csv",rows)
    meta.update(end=utc(),checks=len(rows),records=sum(r["records"] for r in rows))
    print("verified",len(rows),meta["records"],flush=True)
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

def make_catalog(n):
    rows=["<Catalog>\n"]
    for i in range(n):
        rows.append(f'<CUnit id="Unit_{i}" parent="Ref{i%25}"><Name value="U/{i}"/>'
                    f'<Field value="{i%143}"/><Unit value="Unit_{i//10*10}"/>'
                    f'<Type value="Tests/Model {i%40}"/><Flag value="1"/><File value="Данные/{i}.m3"/></CUnit>\n')
    rows.append("</Catalog>")
    return "".join(rows).encode()

def make_triggers(n,sparse):
    rows=["<TriggerData>\r\n"]
    stride=32 if sparse else 5
    for i in range(n):
        if i%stride==0:
            rows.append(f'<Element Type="Trigger" Id="{i}"><Action Type="FunctionCall" Id="{i+1}"/></Element>\r\n')
        elif i%stride==stride-1:
            rows.append(f'<Element Type="Variable" Id="{i}"><Value>Строка {i}</Value></Element>\r\n')
        else:
            kind="Variable" if i%stride==stride-2 else "FunctionCall"
            rows.append(f'<Element Type="FunctionCall" Id="{i}"><Argument Type="{kind}" Id="{i+1}"/>'
                        f'<ValueParam Value="Alpha{i%133}"/></Element>\r\n')
    rows.append("</TriggerData>")
    return "".join(rows).encode()

def make_ui(n,depth):
    result=["<Desc>"]
    for start in range(0,n,depth):
        size=min(n-start,depth)
        for i in range(start,start+size):
            result.append(f'<Frame name="Панель{i%23}" type="Frame"><Anchor side="Top" relative="$parent"/>')
        result.append("</Frame>"*size)
    result.append("</Desc>")
    return "".join(result).encode()

def workloads(scenarios,sizes):
    if "real" in scenarios:
        for doc in MAPS:
            source=defaultdict(list)
            for category,name,blob in components(doc):
                if category in ("trigger","catalog","layout"):
                    source[category].append((name,blob))
            for category,items in source.items():
                yield doc.stem+"-"+category,sum(len(t[1]) for t in items),items
    for n in sizes:
        if "layout" in scenarios:yield "layout",n,[(LAYOUT,make_ui(n,3))]
        if "deep" in scenarios:yield "deep",n,[(LAYOUT,make_ui(n,24))]
        if "tiny" in scenarios:
            for tag,key,head,tail,el in (
                    ("miniData",DATA,"<Catalog>","</Catalog>",'<CUnit id="{}"/>'),
                    ("miniTriggers",TRIGGER,"<TriggerData>","</TriggerData>",'<Element Type="Trigger" Id="{}"/>'),
                    ("miniHidden",TRIGGER,"<TriggerData>","</TriggerData>",'<Element Type="Param" Id="{}"/>')):
                blob=(head+"".join(el.format(i) for i in range(n))+tail).encode()
                yield tag,len(blob),[(key,blob)]
        if "catalog" in scenarios:yield "catalog",n,[(DATA,make_catalog(n))]
        if "trigger" in scenarios:yield "trigger",n,[(TRIGGER,make_triggers(n,True))]
        if "owners" in scenarios:yield "owners",n,[(TRIGGER,make_triggers(n,False))]

def benchmark(dest,args):
    meta=dict(start=utc(),source=digest("xml_records.h"),dll=digest(native.DLL),
              code=digest("core.py"),binding=digest("native.py"),options=vars(args))
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    data=[]
    for scenario,n,items in workloads(args.cases,args.sizes):
        opt=[args.control,args.policy]
        def call(arm):
            return [core.parse_component(name,blob,"ruRU") for name,blob in items]
        with patch.dict(os.environ,SC2_ACCEL_SAVED_XML="off"):
            expected=call(0)
        for (name,blob),ref in zip(items,expected):
            assert not ref[3]
            assert native_rows(name,blob)==ref[0],(scenario,n)
        count=sum(len(r[0]) for r in expected)
        events=args.events
        if n>10000 and scenario in ("trigger","owners","catalog","layout","deep"):events=1
        if scenario.startswith("Dustline"):events=max(events,6)
        trials=[]
        for pair in range(args.pairs):
            for slot in (0,1):
                arm=(pair+slot+int(args.reverse))&1
                options=dict(SC2_ACCEL_SAVED_XML=opt[arm])
                if args.buffer:options["SC2_ACCEL_XML_BUFFER"]=args.buffer[arm]
                with patch.dict(os.environ,**options):
                    for event in range(events):
                        if scenario in ("trigger","owners","catalog","layout","deep"):gc.collect()
                        cpu=time.process_time_ns()
                        t=time.perf_counter_ns()
                        got=call(arm)
                        ms=(time.perf_counter_ns()-t)/1e6
                        spent=(time.process_time_ns()-cpu)/1e6
                        mem=metrics(w.HANDLE(-1))
                        assert got==expected,(scenario,pair,arm)
                        del got
                        trials.append(dict(scenario=scenario,n=n,width=count,op="parse",
                               pair=pair,slot=slot,arm=arm,event=event,ms=ms,cpu_ms=spent,
                               private=mem["private"],rss=mem["peakRSS"],handles=mem["handles"]))
        data.extend(trials)
        save(dest/"data.csv",data)
        summary=stats(data)
        save(dest/"summary.csv",summary)
        r=stats(trials)[0]
        print(scenario,n,count,round(r["a_ms"],2),round(r["b_ms"],2),r["wins"],flush=True)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("--cases",nargs="+",default=["real","trigger","owners","catalog"])
    p.add_argument("--sizes",nargs="+",type=int,default=[1000,5000,20000,50000])
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--events",type=int,default=1)
    p.add_argument("--policy",default="all")
    p.add_argument("--control",default="off")
    p.add_argument("--buffer",nargs=2)
    p.add_argument("--reverse",action="store_true")
    p.add_argument("--verify",type=int,default=0)
    args=p.parse_args()
    folder=OUT/args.name
    folder.mkdir(exist_ok=False,parents=True)
    if args.verify:
        with patch.dict(os.environ,SC2_ACCEL_SAVED_XML="off"):verify(folder,args.verify)
    else:
        benchmark(folder,args)
