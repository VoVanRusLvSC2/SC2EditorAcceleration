"""V16 private module checks. Only the worker created by live132.run is used."""
import os,sys,time,re,hashlib,json
import win32gui as g
import live132 as lab
from live132 import m,ui,clock,note,menu_item,responsive,counts

def cycles(h):
    c=lab.c
    kernel=c.WinDLL("kernel32",use_last_error=True)
    kernel.OpenThread.restype=c.c_void_p
    kernel.OpenThread.argtypes=[c.c_uint,c.c_int,c.c_uint]
    kernel.QueryThreadCycleTime.argtypes=[c.c_void_p,c.POINTER(c.c_ulonglong)]
    kernel.CloseHandle.argtypes=[c.c_void_p]
    handle=kernel.OpenThread(0x800,False,m.get_pid(h,None))
    if not handle:raise c.WinError(c.get_last_error())
    value=c.c_ulonglong()
    try:
        if not kernel.QueryThreadCycleTime(handle,c.byref(value)):raise c.WinError(c.get_last_error())
        return value.value
    finally:
        kernel.CloseHandle(handle)

def digest(items):
    return hashlib.sha256(json.dumps(items,ensure_ascii=False).encode()).hexdigest()

def verify_list(h):
    total=ui.tree_message(h,0x1004)
    if not total:raise ValueError("empty list")
    view=ui.NativeTree(h).access
    labels=[view.accName[i] for i in sorted({1,total//2+1,total})]
    if not all(labels):raise ValueError("empty accessible label")
    return [total,digest(labels)]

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

def find_command(h,name):
    def walk(menu):
        for i in range(g.GetMenuItemCount(menu)):
            sub=g.GetSubMenu(menu,i)
            if sub:yield from walk(sub)
            elif m.caption(menu,i).replace("&","").split("\t")[0].strip()==name:
                yield g.GetMenuItemID(menu,i)
    found=list(walk(g.GetMenu(h)))
    if len(found)!=1 or found[0]<1:raise RuntimeError((name,found))
    return found[0]

def data_actions(h,pid):
    def unique(k,cls):
        result=[x for x in ui.children(h) if m.visible(x) and ui.control_id(x)==k and ui.cls(x)==cls]
        if len(result)!=1:raise RuntimeError((k,len(result)))
        return result[0]
    def guard():
        if ui.pid_of(h)!=pid or not ui.caption(h).startswith("Data - "):raise ValueError("unexpected frame")
    def status():
        return [g.GetWindowText(k)[:32] for k in ui.children(h) if m.visible(k) and ui.cls(k)=="Static" and g.GetWindowText(k)][-3:]
    def count(k):return ui.tree_message(k,0x1004)
    def wait(label,t,begin,cond):
        deadline=clock()+60
        while clock()<deadline:
            guard()
            if responsive(h,ui.caption(h)) and cond():
                evidence=verify_list(unique(1025,"SysListView32"))
                if label in ("fields","Table View"):
                    evidence.extend(verify_list(unique(2025,"SysListView32")))
                elif label=="XML View":
                    evidence.append(ui.tree_message(unique(2029,"Scintilla"),2006))
                result=clock()-t
                spent=cycles(h)-begin
                time.sleep(.12)
                if cond() and responsive(h,ui.caption(h)) and evidence[:2]==verify_list(unique(1025,"SysListView32")):
                    note(label,round(result,4),*evidence,"cycles",spent)
                    return
            time.sleep(.02)
        raise TimeoutError((label,status()))
    def category(label):
        guard()
        cmd=find_command(h,label)
        begin=cycles(h)
        t=clock()
        if not m.post(h,0x111,cmd,0):raise RuntimeError(label)
        wait(label,t,begin,lambda:any(v.startswith(label+":") for v in status()) and count(unique(1025,"SysListView32"))>0)
    def select():
        ctrl=unique(1025,"SysListView32")
        view=ui.NativeTree(ctrl).access
        text=view.accName[1]
        if not text:raise ValueError("missing first row")
        begin=cycles(h)
        t=clock()
        view.accSelect(2,1)
        wait("fields",t,begin,lambda:ui.tree_message(ctrl,0x1032)>0 and count(unique(2025,"SysListView32"))>0)
    for label in ("Actors","Effects","Abilities","Units"):
        category(label)
    ctrl=unique(1025,"SysListView32")
    full=count(ctrl)
    for query in ("Marine",""):
        edit=unique(18,"Edit")
        buf=lab.c.create_unicode_buffer(query)
        begin=cycles(h)
        t=clock()
        if not m.send_timeout(edit,12,0,lab.c.addressof(buf),2,5000,lab.c.byref(lab.c.c_size_t())):raise RuntimeError("edit")
        wait("search" if query else "clear",t,begin,lambda:0<count(ctrl)<full if query else count(ctrl)==full)
    select()
    for label in ("XML View","Table View"):
        guard()
        cmd=find_command(h,label)
        begin=cycles(h)
        t=clock()
        if not m.post(h,0x111,cmd,0):raise RuntimeError(label)
        def ready():
            controls={ui.control_id(k):k for k in ui.children(h) if m.visible(k)}
            if label=="XML View":
                return 2029 in controls and ui.cls(controls[2029])=="Scintilla" and ui.tree_message(controls[2029],2006)>0
            return 2025 in controls and count(controls[2025])>0 and 2029 not in controls
        wait(label,t,begin,ready)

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
        data_actions(h,pid)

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
