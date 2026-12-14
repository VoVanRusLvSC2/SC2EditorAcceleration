"""V16 private module checks. Only the worker created by live132.run is used."""
import os,sys,time,re
from data16 import cycles,digest,verify_list,data_actions
import live132 as lab
from live132 import m,ui,clock,note,menu_item,responsive,counts

def verify_tree(h):
    native=ui.NativeTree(h)
    node=next(native.children(),None)
    if not node:raise ValueError("missing root")
    labels=[]
    for depth in range(5):
        labels.append(native.label(node))
        child=next(native.children(node),None)
        if not child:break
        if not ui.tree_message(h,0x1127,node,32)&32:
            ui.tree_message(h,0x1102,2,node)
            if not ui.tree_message(h,0x1127,node,32)&32:raise ValueError("not expandable")
        node=child
    if not all(labels):raise ValueError("empty path")
    ui.tree_message(h,0x110B,9,node)
    if ui.tree_message(h,0x110A,9)!=node:raise ValueError("selection failed")
    return [ui.tree_message(h,0x1105),digest(labels)]

def measure(pid,desk,started):
    def wait(name,start,begin=0):
        while clock()-start<180:
            for h,t in m.frames(desk,pid,menu_only=False):
                if not t.startswith(name+" - "):continue
                if m.map_caption(t)!="seed.sc2map" and t!=name+" - StarCraft II Editor":continue
                if not responsive(h,t):continue
                reply=clock()-start
                data=counts(h)
                evidence=[]
                if name in ("Data","Triggers","UI"):
                    ident,kind=(1025,"SysListView32") if name=="Data" else (18,"SysTreeView32")
                    targets=[k for k in ui.children(h) if ui.control_id(k)==ident and ui.cls(k)==kind]
                    if len(targets)!=1 or not any(i==ident and n>0 for i,n in data[1]):continue
                    evidence=(verify_list if name=="Data" else verify_tree)(targets[0])
                    if not responsive(h,t):continue
                ready=clock()-start
                spent=cycles(h)-begin if begin else 0
                time.sleep(.16)
                if data[0] and responsive(h,t) and counts(h)==data:
                    note(name,round(reply,4),round(ready,4),evidence,data,"cycles",spent)
                    return h
            time.sleep(.025)
        raise TimeoutError(name)
    def first(frame,name):
        if any(title.startswith(name+" - ") for _,title in m.frames(desk,pid,menu_only=False)):
            raise ValueError(f"{name} already open")
        item=menu_item(frame,name)
        if not item or ui.pid_of(frame)!=pid:raise ValueError(name)
        begin=cycles(frame)
        start=clock()
        if not m.post(frame,0x111,item,0):raise RuntimeError("menu")
        return wait(name,start,begin)
    base=wait("Text",started)
    with lab.extension(pid,base):
        if os.getenv("SC2_WINDOWS")=="1":
            for name in ("Triggers","UI"):
                base=first(base,name)
        h=first(base,"Data")
        data_actions(h,pid,note,lambda k:ui.pid_of(k)==pid,responsive)

if __name__=="__main__":
    if len(sys.argv)!=3 or not re.fullmatch(r"[a-z0-9-]+",sys.argv[1]) or sys.argv[2] not in ("plain","assets"):
        raise ValueError("use a new session name and plain or assets")
    lab.directory=lab.ROOT/".work/v16"/sys.argv[1]
    # Both arms use the worker built by build-lab15.ps1 with its own catalog disabled.
    lab.toolkit.SDK=lab.ROOT/".work/sdk-lab15"
    lab.release=os.getenv("SC2_V16_TRIAL")!="1"
    os.environ["SC2_LAB_COMMANDS"]="1"
    lab.measure=measure
    lab.run()
