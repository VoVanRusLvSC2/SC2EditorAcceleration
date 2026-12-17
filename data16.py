"""Optional Data comparison on a caller-verified frame, no file commands."""
import ctypes as c
import hashlib
import json
import time
from time import perf_counter as clock
import win32gui as g
import modules as m
import picker_windows as ui

ACTIONS=("Actors","Effects","Abilities","Units","search","clear","fields","XML View","Table View")
LABELS={"Actors":("Actors","Акторы","Актёры","Актеры","Действующие лица"),
        "Effects":("Effects","Эффекты"), "Abilities":("Abilities","Способности"),
        "Units":("Units","Боевые единицы","Юниты"),
        "XML View":("XML View","XML","Просмотр XML","Вид XML"),
        "Table View":("Table View","Таблица","Табличный вид")}

def responsive(h,title):
    return m.responsive_document(h,title)

def cycles(h):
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

def find_command(h,name):
    def walk(menu):
        for i in range(g.GetMenuItemCount(menu)):
            sub=g.GetSubMenu(menu,i)
            if sub:yield from walk(sub)
            elif m.caption(menu,i).replace("&","").split("\t")[0].strip() in LABELS[name] and not m.flags(menu,i,0x400)&3:
                yield g.GetMenuItemID(menu,i)
    found=list(walk(g.GetMenu(h)))
    if len(found)!=1 or found[0]<1:raise RuntimeError((name,found))
    return found[0]

def data_actions(h,pid,note,check,respond=responsive, categories=ACTIONS[:4]):
    def unique(k,cls):
        result=[x for x in ui.children(h) if m.visible(x) and ui.control_id(x)==k and ui.cls(x)==cls]
        if len(result)!=1:raise RuntimeError((k,len(result)))
        return result[0]
    def guard():
        if ui.pid_of(h)!=pid or not ui.caption(h).startswith(("Data - ","Данные - ")) or not check(h):
            raise ValueError("unexpected frame or activity")
    def status():
        return [g.GetWindowText(k)[:32] for k in ui.children(h) if m.visible(k) and ui.cls(k)=="Static" and g.GetWindowText(k)][-3:]
    def count(k):return ui.tree_message(k,0x1004)
    def wait(label,t,begin,cond):
        deadline=clock()+60
        while clock()<deadline:
            guard()
            if respond(h,ui.caption(h)) and cond():
                evidence=verify_list(unique(1025,"SysListView32"))
                if label in ("fields","Table View"):
                    evidence.extend(verify_list(unique(2025,"SysListView32")))
                elif label=="XML View":
                    evidence.append(ui.tree_message(unique(2029,"Scintilla"),2006))
                result=clock()-t
                spent=cycles(h)-begin
                time.sleep(.12)
                if cond() and respond(h,ui.caption(h)) and evidence[:2]==verify_list(unique(1025,"SysListView32")):
                    note(label,round(result,4),*evidence,"cycles",spent)
                    return
            time.sleep(.02)
        raise TimeoutError(label)
    def category(label):
        guard()
        cmd=find_command(h,label)
        guard()
        begin=cycles(h)
        t=clock()
        if not m.post(h,0x111,cmd,0):raise RuntimeError(label)
        wait(label,t,begin,lambda:any(v.startswith(tuple(n+":" for n in LABELS[label])) for v in status()) and count(unique(1025,"SysListView32"))>0)
    def select():
        ctrl=unique(1025,"SysListView32")
        view=ui.NativeTree(ctrl).access
        text=view.accName[1]
        if not text:raise ValueError("missing first row")
        guard()
        begin=cycles(h)
        t=clock()
        view.accSelect(2,1)
        wait("fields",t,begin,lambda:ui.tree_message(ctrl,0x1032)>0 and count(unique(2025,"SysListView32"))>0)
    guard()
    if ui.tree_message(unique(18,"Edit"),14) or not any(v.startswith(tuple(n+":" for n in LABELS["Units"])) for v in status()):
        raise ValueError("expected Units without a filter")
    for label in categories:
        category(label)
    ctrl=unique(1025,"SysListView32")
    full=count(ctrl)
    for query in (("Marine" if ui.caption(h).startswith("Data - ") else "Морпех"),""):
        edit=unique(18,"Edit")
        buf=c.create_unicode_buffer(query)
        guard()
        begin=cycles(h)
        t=clock()
        if not m.send_timeout(edit,12,0,c.addressof(buf),2,5000,c.byref(c.c_size_t())):raise RuntimeError("edit")
        wait("search" if query else "clear",t,begin,lambda:0<count(ctrl)<full if query else count(ctrl)==full)
    select()
    for label in ("XML View","Table View"):
        guard()
        cmd=find_command(h,label)
        guard()
        begin=cycles(h)
        t=clock()
        if not m.post(h,0x111,cmd,0):raise RuntimeError(label)
        def ready():
            controls={ui.control_id(k):k for k in ui.children(h) if m.visible(k)}
            if label=="XML View":
                return 2029 in controls and ui.cls(controls[2029])=="Scintilla" and ui.tree_message(controls[2029],2006)>0
            return 2025 in controls and count(controls[2025])>0 and 2029 not in controls
        wait(label,t,begin,ready)
