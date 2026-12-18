"""Real ttk widgets and production search callbacks. No editor, graphics or navigation."""
import argparse
import ctypes as c
from ctypes import wintypes as w
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import queue
import sys
import threading
import time
import traceback
from types import SimpleNamespace
from bench_v10_profile import metrics,save,utc,OUT,digest
from bench_v10_pairs import stats
from private_tk_v10 import launch,check_desktop

now=time.perf_counter

class Document:
    def __init__(self,n):
        import native
        self.rows=[("Unit",f"Каталог{i:06d}",f"Юнит #{i%100}","CUnit","Карта","","","UnitData") for i in range(n)]
        self.index=native.SearchIndex([f"{r[1].casefold()} {r[2].casefold()}" for r in self.rows])
        self.paths={}
        self.warnings=[]
        self.padding=bytes(2*1024*1024)
        self.heavy=False
        self.entered=threading.Event()
        self.stopped=0
    def search(self,query,scope):
        return self.interactive_search(query,scope,None)
    def interactive_search(self,query,scope,cancelled):
        if self.heavy:
            # Competing CPU work with a real GIL release, no editor process.
            hashlib.sha256(self.padding).digest()
        if scope=="UI":
            self.entered.set()
        try:
            return list(self.index.positions(query.casefold().split(),400,cancelled=cancelled))
        except InterruptedError:
            self.stopped+=1
            raise
    def expected(self,token):
        if token=="нет":return []
        if token=="юнит":return list(range(min(len(self.rows),400)))
        if token.startswith("юнит "):
            key=int(token.split()[1][1:])
            return list(range(key,len(self.rows),100))[:400]
        return [int(token[-6:])]


class Status:
    def __init__(self,bench):
        self.bench=bench
    def set(self,value):
        self.bench.completed(value)


class Session:
    def __init__(self,root,document,case,policy,events):
        from tkinter import StringVar,ttk
        from ui_delivery import inbox
        from panel import Panel
        from model_picker import Picker
        self.root=root
        self.tk=root.tk
        self.doc=document
        self.case=case
        self.policy=policy
        self.panel=case.startswith("panel")
        self.entry=case.startswith("panel-entry")
        self.heavy=case.endswith("work")
        document.heavy=self.heavy
        self.events=events
        self.data=[]
        self.start=None
        self.timers=set()
        self.owner=threading.get_ident()
        size=3 if self.panel and case.endswith("switch") else 1
        self.pool=ThreadPoolExecutor(size)
        barrier=threading.Barrier(size)
        for task in [self.pool.submit(barrier.wait,3) for _ in range(size)]:task.result()
        self.wakes=0
        self.done=False
        self.worker_done={}
        self.instance=p=Panel.__new__(Panel) if self.panel else Picker.__new__(Picker)
        p.root=self
        p.query=StringVar(root)
        p.version=0
        p.table=ttk.Treeview(root,columns=("one","two","three","four"),show="headings",height=12)
        p.table.pack()
        os.environ["SC2_ACCEL_DELIVERY"]=policy
        p.events=inbox(root,self.dispatch)
        if policy!="poll":assert p.events.enabled
        original=p.events
        session=self
        class Recorded:
            def __getattr__(self,name):
                return getattr(original,name)
            def put(self,item):
                if session.panel or item[0]=="results":
                    key=item[3] if session.panel else item[1]
                    session.worker_done[key]=now()
                original.put(item)
        p.events=Recorded()
        self.inbox=original
        self.inputs=0
        if self.panel:
            p.pool=self.pool
            p.lib=document
            p.pending={}
            p.group=StringVar(root,value="Data")
            p.status=Status(self)
            p.clear=lambda:None
            p.editor_pid=None
            p.after=None
            if self.entry:
                search=p.search
                def invoked():
                    search()
                    self.key=p.pending["search"]
                p.search=invoked
        else:
            p.window=root
            p.finder=self.pool
            p.closed=False
            p.private=True
            p.pid=os.getpid()
            p.process=w.HANDLE(-1)
            p.diagnostic=False
            p.warm=None
            p.scope=StringVar(root,value="Data")
            p.generation=0
            p.results=[]
            p.feedback=Status(self)
            p.next_scene_check=p.next_source_check=float("inf")
            p.asset_query=""
            p.blocks=[]
            p.scene_rows=[]
            p.context=(None,True)
            p.signature="saved"
            p.search_job=None
            p.prepare_saved=lambda key:document
        root.update_idletasks()
        self.event_index=0
        p.poll()
        self.before=metrics(w.HANDLE(-1))

    def after(self,delay,fn,*args):
        def invoke():
            self.timers.discard(timer)
            self.wakes+=1
            fn(*args)
        timer=self.root.after(delay,invoke)
        self.timers.add(timer)
        return timer
    def after_idle(self,fn,*args):
        return self.after("idle",fn,*args)
    def after_cancel(self,timer):
        self.timers.discard(timer)
        self.root.after_cancel(timer)
    def stop_timers(self):
        for timer in tuple(self.timers):
            self.after_cancel(timer)
    def dispatch(self):
        self.wakes+=1
        self.instance._deliver()

    def schedule(self):
        if self.event_index>=self.events:
            self.done=True
            self.stop_timers()
            if hasattr(self.inbox,"close"):
                self.inbox.close(self.root.quit)
            else:
                self.root.quit()
            return
        i=self.event_index
        p=self.instance
        tokens=(f"каталог{i:06d}","юнит","нет",f"юнит #{10+i%80}")
        if self.case.endswith("select"):
            tokens=(f"каталог{(i*7727)%len(self.doc.rows):06d}","нет")
        self.token=tokens[i%len(tokens)]
        self.expected=self.doc.expected(self.token)
        self.stopped=self.doc.stopped
        self.before_cpu=time.process_time()
        self.earlier=self.wakes
        self.start=now()
        if self.case.endswith("switch"):
            group=p.group if self.panel else p.scope
            group.set("UI")
            self.doc.entered.clear()
            p.query.set("нет")
            p.search()
            assert self.doc.entered.wait(2)
            group.set("Data")
            self.inputs+=1
        if self.case.endswith("burst"):
            for stale in ("юнит","каталог000005","нет"):
                p.query.set(stale)
                if self.entry:p.schedule_search()
                else:p.search()
                self.inputs+=1
        p.query.set(self.token)
        self.inputs+=1
        if self.entry:
            p.schedule_search()
        else:
            p.search()
            self.key=p.pending["search"] if self.panel else p.generation

    def completed(self,value):
        assert threading.get_ident()==self.owner
        p=self.instance
        applied=now()
        assert self.start is not None and self.key in self.worker_done,(self.case,value)
        ready=self.worker_done[self.key]
        assert ready>=self.start
        self.worker_done.clear()
        self.ready=ready
        self.applied=applied
        self.root.after_idle(self.review)

    def review(self):
        finish=now()
        p=self.instance
        cpu=time.process_time()-self.before_cpu
        keys=p.table.get_children()
        expected=[self.doc.rows[i][1] for i in self.expected]
        if self.panel:
            assert list(keys)==list(map(str,self.expected)),(keys[:3],self.token)
        else:
            assert len(keys)==len(expected) and [row[1] for row in p.results]==expected
        if keys:
            for i in {0,len(keys)//2,len(keys)-1}:
                shown=p.table.set(keys[i],"two")
                title=self.doc.rows[self.expected[i]][2]
                assert shown==(expected[i] if self.panel else f"{title} ({expected[i]})"),(self.token,shown)
        m=metrics(w.HANDLE(-1))
        self.data.append(dict(ms=1000*(finish-self.start),compute=1000*(self.ready-self.start),
                            apply=1000*(self.applied-self.ready),idle=1000*(finish-self.applied),
                            event=self.event_index,rows=len(keys),wakes=self.wakes-self.earlier,
                            cancelled=self.doc.stopped-self.stopped,
                            cpu_ms=cpu*1000,handles=m["handles"],private=m["private"],rss=m["peakRSS"],
                            posts=getattr(self.inbox,"posts",0),failures=getattr(self.inbox,"failures",0)))
        self.event_index+=1
        self.start=None
        self.root.after(0,self.schedule)

    def run(self):
        def error(*args):
            self.error="".join(traceback.format_exception(*args))
            self.root.quit()
        self.error=""
        self.root.report_callback_exception=error
        prior=set(self.tk.call("after","info"))
        self.root.after_idle(self.schedule)
        timeout=self.root.after(15000,self.root.quit)
        self.root.mainloop()
        self.root.after_cancel(timeout)
        self.stop_timers()
        if hasattr(self.inbox,"close"):self.inbox.close()
        self.pool.shutdown()
        self.instance.table.destroy()
        if self.error:raise RuntimeError(self.error)
        outstanding=set(self.tk.call("after","info"))-prior
        assert not self.timers and not outstanding,(self.case,outstanding)
        assert self.done and len(self.data)==self.events
        assert not self.data[-1]["failures"]
        return self.data


def summarize(trials):
    return stats([dict(data,op=op,ms=data[op]) for data in trials for op in ("ms","apply","compute","idle")])

def footprint():
    h=w.HANDLE(-1)
    result=metrics(h)
    user=c.windll.user32
    result.update(gdi=user.GetGuiResources(h,0),gui=user.GetGuiResources(h,1),
                  python_threads=threading.active_count())
    return result

def child(desk,dest,arguments):
    check_desktop(desk)
    import tkinter as tk
    from ui_delivery import Inbox
    root=tk.Tk()
    root.title("SC2 CPU event delivery")
    root.geometry("860x370")
    root.update()
    args=SimpleNamespace(**json.loads(arguments))
    if args.workers:os.environ["SC2_ACCEL_THREADS"]=str(args.workers)
    if getattr(args,"engine",None):
        if args.engine=="passive":
            os.environ["OMP_WAIT_POLICY"]="PASSIVE"
            os.environ["SC2_ACCEL_SEARCH_TEAM"]="omp"
        else:
            os.environ["SC2_ACCEL_SEARCH_TEAM"]=args.engine
    doc=Document(args.n)
    trials=[]
    sizes=[]
    meta=dict(start=utc(),options=vars(args),versions=dict(tk=root.tk.call("info","patchlevel")),
              code={f:digest(f) for f in ("ui_delivery.py","model_picker.py","panel.py","native.py",
                                           "bench_v10_delivery.py","tk_rows.py","workload.py","bin/SC2EditorAccelerator.dll")})
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    initial=footprint()
    for pair in range(-1,args.pairs):
        for slot_case in range(len(args.cases)):
            case=args.cases[(pair+slot_case)%len(args.cases)]
            for slot in ((0,) if getattr(args,"single",False) else (0,1)):
                arm=slot^((pair+int(args.reverse))&1)
                if args.trace:
                    print("trial",pair,case,slot,args.policies[arm],file=sys.stderr,flush=True)
                if getattr(args,"cancel",None):
                    os.environ["SC2_ACCEL_PANEL_CANCEL"]=args.cancel[arm]
                if getattr(args,"batch",None):
                    os.environ["SC2_ACCEL_TK_BATCH"]=args.batch[arm]
                if getattr(args,"interactive",None) or getattr(args,"extended",None):
                    from workload import budget
                    assert budget.used==0
                    if getattr(args,"interactive",None):
                        budget.interactive_limit=args.interactive[arm]
                        budget.scan_limit=2
                    if getattr(args,"extended",None):
                        budget.scan_limit=args.extended[arm]
                    doc.index._recent=doc.index._prefix=None
                session=Session(root,doc,case,args.policies[arm],args.events)
                data=session.run()
                del session
                if args.collect:
                    import gc
                    root.report_callback_exception=tk.Tk.report_callback_exception.__get__(root,tk.Tk)
                    gc.collect()
                    root.update_idletasks()
                sizes.append(dict(case=case,pair=pair,slot=slot,arm=arm,**footprint()))
                assert not Inbox.active
                if pair>=0:
                    trials.extend(dict(scenario=case,n=args.n,width=0,pair=pair,slot=slot,arm=arm,
                                       **event) for event in data)
        if pair>=0:
            save(dest/"data.csv",trials)
    idle=None
    if getattr(args,"tail",0):
        before=time.process_time()
        start=time.perf_counter()
        time.sleep(args.tail/1000)
        idle=[1000*(time.perf_counter()-start),1000*(time.process_time()-before)]
    save(dest/"lifecycle.csv",sizes)
    if not getattr(args,"single",False):
        save(dest/"summary.csv",summarize(trials))
    root.destroy()
    meta.update(end=utc(),sessions=len(sizes),idle=idle,initial=initial,
                final=footprint())
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--child":
        folder=Path(sys.argv[3])
        import faulthandler
        sys.stderr=(folder/"stderr.log").open("w",encoding="utf8")
        faulthandler.enable(sys.stderr)
        try:child(sys.argv[2],folder,sys.argv[4])
        except BaseException:
            (folder/"failure.txt").write_text(traceback.format_exc(),"utf8")
            raise
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("--cases",nargs="+",default=["panel","picker","panel-work","picker-work",
                                                    "panel-burst","picker-burst"])
        p.add_argument("--policies",nargs=2,default=["poll","idle"])
        p.add_argument("--trace",action="store_true")
        p.add_argument("--workers",type=int,default=0)
        p.add_argument("--engine")
        p.add_argument("--batch",nargs=2)
        p.add_argument("--cancel",nargs=2)
        p.add_argument("--extended",type=int,nargs=2,choices=(2,4,8,16))
        p.add_argument("--interactive",type=int,nargs=2,choices=(1,2,4,8,16))
        p.add_argument("--collect",action="store_true")
        p.add_argument("--events",type=int,default=8)
        p.add_argument("--pairs",type=int,default=7)
        p.add_argument("--n",type=int,default=50000)
        p.add_argument("--reverse",action="store_true")
        opts=p.parse_args()
        folder=OUT/opts.name
        folder.mkdir(parents=True)
        launch(__file__,folder,json.dumps(vars(opts)),timeout=600)
