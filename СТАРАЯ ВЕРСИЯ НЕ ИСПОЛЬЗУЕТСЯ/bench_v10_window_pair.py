"""Paired V9 and V10 controls in separate private Tk processes. Synthetic document."""
import argparse
import csv
from functools import lru_cache
import gc
import json
from pathlib import Path
import sys
import threading
import traceback
from bench_v10_profile import OUT,digest,utc,save
from private_tk_v10 import launch,check_desktop
from bench_v10_delivery import Document,Session,footprint,summarize

def child(desk,folder,build,settings):
    check_desktop(desk)
    sys.path.insert(0,str(build))
    import tkinter as tk
    import core,native,model_picker,panel,workload
    from ui_delivery import Inbox
    for target in (core,native,model_picker,panel,workload):
        assert Path(target.__file__).resolve().parent==build
    assert Path(native.DLL).resolve().parent.parent==build
    class Source(Document):
        def __init__(self,n):
            super().__init__(n)
            lib=self.lib=core.Library.__new__(core.Library)
            lib.groups={g:(range(n),self.index) for g in ("Data","UI")}
            lib._query_context=threading.local()
            lib.search=lru_cache(maxsize=128)(lib._search)
        def interactive_search(self,query,scope,cancelled):
            if self.heavy:
                import hashlib
                hashlib.sha256(self.padding).digest()
            if scope=="UI":self.entered.set()
            try:return self.lib.interactive_search(query,scope,cancelled)
            except InterruptedError:
                self.stopped+=1
                raise
    cli=json.loads(settings)
    source=Source(cli["n"])
    rows=[]
    lifecycle=[]
    root=tk.Tk()
    root.title("SC2 CPU event delivery")
    root.geometry("860x370")
    root.update()
    for case in cli["cases"]:
        source.lib.search.cache_clear()
        if hasattr(source.index,"_previous"):source.index._previous=None
        if hasattr(source.index,"_recent"):source.index._recent=None
        if hasattr(source.index,"_prefix"):source.index._prefix=None
        session=Session(root,source,case,"timer" if cli["arm"] else "poll",cli["events"])
        data=session.run()
        rows.extend(dict(scenario=case,n=cli["n"],width=0,pair=cli["pair"],arm=cli["arm"],
                         slot=cli["slot"],**ev) for ev in data)
        del session
        root.report_callback_exception=tk.Tk.report_callback_exception.__get__(root,tk.Tk)
        gc.collect()
        root.update_idletasks()
        assert not Inbox.active
        lifecycle.append(dict(scenario=case,pair=cli["pair"],slot=cli["slot"],arm=cli["arm"],**footprint()))
    root.destroy()
    (folder/"trial.json").write_text(json.dumps(dict(data=rows,life=lifecycle,dll=digest(native.DLL))),"utf8")

def compare(args):
    folder=OUT/args.name
    folder.mkdir(parents=True)
    roots=[args.base.resolve(strict=True),args.target.resolve(strict=True)]
    names=("native.py","workload.py","model_picker.py","core.py","panel.py","bin/SC2EditorAccelerator.dll")
    markers=[{name:digest(r/name) for name in names} for r in roots]
    meta=dict(start=utc(),pairs=args.pairs,events=args.events,variants=markers,cases=args.cases,
              n=args.n,reverse=args.reverse,code=digest(__file__),widget=digest("bench_v10_delivery.py"))
    (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    rows=[]
    life=[]
    for p in range(args.pairs):
        previous=None
        start=p%len(args.cases)
        cases=args.cases[start:]+args.cases[:start]
        for slot in (0,1):
            a=slot^((p+int(args.reverse))&1)
            settings=dict(cases=cases,pair=p,slot=slot,arm=a,n=args.n,events=args.events)
            output=folder/"trial.json"
            if output.exists():raise FileExistsError(output)
            launch(__file__,folder,roots[a],json.dumps(settings))
            trial=json.loads(output.read_text("utf8"))
            output.unlink()
            assert trial["dll"]==markers[a]["bin/SC2EditorAccelerator.dll"]
            identity=[(r["scenario"],r["event"],r["rows"]) for r in trial["data"]]
            assert previous is None or previous==identity
            previous=identity
            rows.extend(trial["data"])
            life.extend(trial["life"])
        print("validated",p+1,len(rows),"updates",flush=True)
        save(folder/"data.csv",rows)
        save(folder/"lifecycle.csv",life)
    save(folder/"summary.csv",summarize(rows))
    meta["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--child":
        folder=Path(sys.argv[3])
        try:child(sys.argv[2],folder,Path(sys.argv[4]),sys.argv[5])
        except BaseException:
            (folder/"failure.txt").write_text(traceback.format_exc(),"utf8")
            raise
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("base",type=Path)
        p.add_argument("--target",type=Path,default=Path("."))
        p.add_argument("--pairs",type=int,default=22)
        p.add_argument("--events",type=int,default=8)
        p.add_argument("--n",type=int,default=50000)
        p.add_argument("--cases",nargs="+",default="panel-entry picker panel-entry-work picker-work panel-entry-burst picker-burst".split())
        p.add_argument("--reverse",action="store_true")
        compare(p.parse_args())
