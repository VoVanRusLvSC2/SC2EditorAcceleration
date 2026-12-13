"""Independent Tk notification lifecycle checks, with no editor or game."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import sys
import threading
import traceback
from unittest.mock import patch
from bench_v10_profile import save,utc,OUT,digest
from private_tk_v10 import check_desktop,launch

def check_rows(root):
    from tkinter import ttk
    from tk_rows import apply
    table=ttk.Treeview(root,columns=("one","two","three","four"),show="headings",height=10)
    table.pack()
    sample=["01","текст","😀","字","$value","{brace","}","repeated name",
            "x\\", "a\nb", "[set changed 1]", "1; set changed 1", "", "a\tb", "  "]
    root.tk.call("set","changed",0)
    expected=[]
    for mode in ("0","1"):
        table.delete(*table.get_children())
        os.environ["SC2_ACCEL_TK_BATCH"]=mode
        changes,additions=[],[]
        for i in range(400):
            vals=tuple(sample[(i+j)%len(sample)] for j in range(4))
            additions.extend((str(i),vals))
            if i%2:
                changes.extend((str(i),vals[::-1]))
        apply(table,(),additions)
        table.selection_set(("1","14","45"))
        table.focus("45")
        table.yview_moveto(.34)
        initial=table.yview()
        apply(table,changes,())
        assert table.selection()==("1","14","45") and table.focus()=="45"
        assert initial==table.yview()
        assert int(root.tk.call("set","changed"))==0
        actual=[tuple(table.set(str(i),j) for j in ("one","two","three","four")) for i in range(400)]
        if mode=="0":expected=actual
        else:assert actual==expected
    table.destroy()

def selection_drag(root):
    from tkinter import ttk
    from tk_rows import apply
    os.environ["SC2_ACCEL_TK_BATCH"]="1"
    entry=ttk.Entry(root)
    table=ttk.Treeview(root,columns=("one","two"),show="headings",height=10)
    entry.pack()
    table.pack()
    entry.insert(0,"Сохранить текущий ввод")
    additions=[]
    for i in range(400):additions.extend((str(i),("Данные",str(i))))
    apply(table,(),additions)
    root.update()
    focus=[]
    events=[]
    for widget in (entry,table):
        widget.bind("<FocusIn>",lambda ev:focus.append(ev.widget))
    for evt in ("<ButtonPress-1>","<B1-Motion>","<ButtonRelease-1>"):
        table.bind(evt,lambda ev:events.append(str(ev.type)),add="+")
    for step in range(64):
        entry.focus_set()
        entry.event_generate("<FocusIn>")
        table.focus_set()
        table.event_generate("<FocusIn>")
        key=str(step%5)
        x,y,w,h=table.bbox(key,"one")
        x+=w//2
        y+=h//2
        table.event_generate("<ButtonPress-1>",x=x,y=y)
        table.event_generate("<B1-Motion>",x=x+8,y=y,state=256)
        selected=table.selection()
        actual=table.focus()
        assert actual==key and key in selected,(actual,key,selected)
        changes=[]
        for i in range(20):changes.extend((str(i),(str(step),str(i))))
        apply(table,changes,())
        assert table.focus()==actual and table.selection()==selected
        table.event_generate("<ButtonRelease-1>",x=x+8,y=y,state=256)
        entry.focus_set()
        entry.event_generate("<FocusIn>")
        root.update_idletasks()
        assert entry.get()=="Сохранить текущий ввод"
        assert len(table.get_children())==400
    assert len(events)>=64*3 and len(focus)>=64*3,(len(events),len(focus))
    table.destroy()
    entry.destroy()
    return dict(cycles=64,events=len(events),focus=len(focus))

def verify(desktop,folder,count):
    check_desktop(desktop)
    import tkinter as tk
    from bench_v10_delivery import footprint
    import ui_delivery
    from ui_delivery import inbox,Inbox
    os.environ["SC2_ACCEL_DELIVERY"]="timer"
    meta=dict(start=utc(),code=digest("ui_delivery.py"),cycles=count)
    root=tk.Tk()
    check_rows(root)
    meta["selection"]=selection_drag(root)
    root.withdraw()
    root.update()
    errors=[]
    def on_error(*args):
        errors.append("".join(traceback.format_exception(*args)))
        root.quit()
    root.report_callback_exception=on_error
    thread=threading.get_ident()
    with patch.object(ui_delivery,"_thread_cleanup",return_value=None):
        offline=inbox(root,lambda:None)
        assert not offline.enabled
        offline.put(2)
        assert offline.get_nowait()==2
        offline.close()
    states=[]
    with ThreadPoolExecutor(4) as pool:
        for i in range(count):
            values=[]
            finished=[]
            phase=("pending","closing","burst","reentry","early","failed")[i%6]
            def release():
                assert threading.get_ident()==thread
                assert not channel.enabled and channel.closed and not channel.worker.is_alive()
                assert channel not in Inbox.active and not channel.root
                channel.put("late")
                assert channel.empty()
                finished.append(True)
                root.quit()
            def close():
                channel.close(release)
                channel.close()
            def drain():
                assert threading.get_ident()==thread
                while not channel.empty():
                    values.append(channel.get_nowait())
                if phase=="reentry" and len(values)==1:
                    channel.put(2)
                    return
                if phase=="burst":
                    assert values==list(range(500))
                close()
            channel=inbox(root,drain)
            assert channel.enabled
            def start():
                if phase=="burst":
                    def put_many():
                        for j in range(500):channel.put(j)
                    pool.submit(put_many).result(timeout=3)
                elif phase=="pending":
                    channel.put(1)
                    close()
                elif phase=="closing":
                    pool.submit(channel.put,1)
                    close()
                elif phase=="early":
                    pass
                elif phase=="failed":
                    # Simulate unavailable Tcl dispatch. Timer remains able to consume.
                    def unavailable():
                        raise tk.TclError("test")
                    old=channel.root
                    class Fail:
                        class tk:
                            @staticmethod
                            def call(*args):unavailable()
                    channel.root=Fail
                    channel.put(1)
                    def check():
                        if channel.worker.is_alive():
                            root.after(1,check)
                        else:
                            channel.root=old
                            assert channel.failures==1 and not channel.enabled
                            drain()
                    root.after(1,check)
                else:
                    channel.put(1)
            if phase=="early":
                channel.put(1)
            else:
                root.after(0,start)
            watchdog=root.after(5000,root.quit)
            root.mainloop()
            root.after_cancel(watchdog)
            if errors:raise RuntimeError(errors)
            assert finished,(i,phase)
            if phase in ("pending","closing"):assert not values
            if phase=="burst":assert channel.posts==1 and len(values)==500
            if phase=="reentry":assert values==[1,2]
            if phase in ("early","failed"):assert values==[1]
            if i%12==11:
                import gc
                gc.collect()
            states.append(dict(cycle=i,case=phase,posts=channel.posts,signals=channel.signals,
                               values=len(values),**footprint()))
    assert not Inbox.active
    root.destroy()
    save(folder/"lifecycle.csv",states)
    meta.update(end=utc(),final=footprint())
    (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--child":
        folder=Path(sys.argv[3])
        try:verify(sys.argv[2],folder,int(sys.argv[4]))
        except BaseException:
            (folder/"failure.txt").write_text(traceback.format_exc(),"utf8")
            raise
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("--cycles",type=int,default=300)
        args=p.parse_args()
        folder=OUT/args.name
        folder.mkdir(parents=True)
        launch(__file__,folder,args.cycles)
