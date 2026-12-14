"""Compare first Data navigation to the same named object on a disposable worker."""
import ctypes as c
import os,sys,time
import live16 as trial,live132 as lab,data16 as d
from live16 import ui,m,note,clock

def jump(h,pid,note,check,respond):
    def control(frame,i,cls):
        k,=[x for x in ui.children(frame) if m.visible(x) and ui.control_id(x)==i and ui.cls(x)==cls]
        if ui.pid_of(k)!=pid:raise ValueError("control owner")
        return k
    edit=control(h,18,"Edit")
    rows=control(h,1025,"SysListView32")
    full=d.verify_list(rows)
    if full[0]!=1097 or ui.tree_message(edit,14):raise ValueError("initial state")
    def send(k,msg,wp,lp):
        if not check(h) or ui.pid_of(k)!=pid:raise ValueError("owner")
        if not m.send_timeout(k,msg,wp,lp,2,5000,c.byref(c.c_size_t())):raise RuntimeError("edit")
    def wait(fn):
        t=clock()
        while clock()-t<15:
            r=fn()
            if r:return r
            time.sleep(.01)
        raise TimeoutError("state")
    def ready():
        return check(h) and respond(h,ui.caption(h))
    desk=m.thread_desk(m.kernel.GetCurrentThreadId())
    fast=sys.argv[2]=="assets"
    query="Marine"
    buf=c.create_unicode_buffer(query)
    view=ui.NativeTree(rows).access
    start=clock()
    if fast:
        if not m.post(edit,0x204,10,0x30004):raise ValueError("right click")
        w=wait(lambda:next((k for k,t in m.frames(desk,pid,False) if t=="Data - Quick jump" and d.g.GetWindow(k,4)==h),None))
        try:
            search=control(w,161,"Edit")
            box=control(w,162,"ListBox")
            opened=clock()-start
            send(search,12,0,c.addressof(buf))
            matches=ui.tree_message(box,0x18b)
            if not 0<matches<=200:raise ValueError("no results")
            found=clock()-start
            if not m.post(w,0x111,1,0):raise RuntimeError("confirm")
            wait(ready)
        finally:
            if d.g.IsWindow(w) and ui.pid_of(w)==pid:m.post(w,0x111,2,0)
    else:
        opened=0
        send(edit,12,0,c.addressof(buf))
        wait(lambda:ready() and ui.tree_message(rows,0x1004)==6)
        found=clock()-start
        matches=6
        # First match on this fixture. Do not charge MSAA label reads to the filter.
        view.accSelect(2,1)
    fields=control(h,2025,"SysListView32")
    wait(lambda:ready() and ui.tree_message(rows,0x1032)==1 and ui.tree_message(fields,0x1004)>0)
    elapsed=clock()-start
    selected=ui.tree_message(rows,0x100c,-1,2)
    label=ui.NativeTree(rows).access.accName[selected+1]
    result=d.verify_list(fields)
    note("jump" if fast else "filter",opened,found,elapsed,matches,d.digest([label]),*result)
    time.sleep(.65)
    if not ready() or d.verify_list(fields)!=result or ui.tree_message(rows,0x100c,-1,2)!=selected:raise ValueError("unstable")
    if matches!=6 or result[0]!=199 or d.digest([label])!="5379cd26f347e960f534e08eeacbe6edd2b02189117813dfadbaa71c9e5769fd":
        raise ValueError("different selected object")
    if fast and (ui.tree_message(edit,14) or d.verify_list(rows)!=full):raise ValueError("filter changed")
    note("verified",True)
if __name__=="__main__":
    import re
    if len(sys.argv)!=3 or not re.fullmatch(r"[a-z0-9-]+",sys.argv[1]) or sys.argv[2] not in ("plain","assets"):
        raise ValueError("label and plain/assets")
    trial.data_actions=jump
    lab.directory=lab.ROOT/".work/v16"/sys.argv[1]
    lab.toolkit.SDK=lab.ROOT/".work/sdk-lab15"
    lab.release=True
    lab.measure=trial.measure
    os.environ.update(SC2_LAB_COMMANDS="1",SC2_WINDOWS="0",SC2_LAB_NORMAL="1")
    lab.run()
