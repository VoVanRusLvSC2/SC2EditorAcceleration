"""First-use tests shared by the private and foreground Editor drivers."""
import ctypes as c
from time import perf_counter as clock, sleep
import win32gui as gui
import modules as win
import picker_windows as ui
import data16
from live16 import verify_tree, responsive, menu_item
from profile17 import profile

SCENARIOS=("Data","Actors","Models","UI","Triggers")
CATEGORIES=("Actors","Models")


def first_use(pid,frames,source,scenario,record,folder,etw,check=lambda:None,screen=None):
    if etw:
        import win32api,win32process,json
        process=win32api.OpenProcess(0x410,False,pid)
        try:
            image=win32process.EnumProcessModules(process)[0]
            (folder/"image.json").write_text(json.dumps(dict(pid=pid,tid=win.get_pid(source,None),
                image=image,name=__import__("pathlib").Path(win32process.GetModuleFileNameEx(process,image)).name)))
        finally:
            process.Close()
    def owner(h):
        check()
        if not gui.IsWindow(h) or ui.pid_of(h)!=pid:
            raise RuntimeError("lost foreground ownership")

    def unique(h,ident,kind):
        matches=[k for k in ui.children(h) if ui.control_id(k)==ident and
                 ui.cls(k)==kind and win.visible(k)]
        if len(matches)!=1:
            raise ValueError((ident,len(matches)))
        owner(matches[0])
        return matches[0]

    def until(test,timeout=120):
        end=clock()+timeout
        while clock()<end:
            check()
            value=test()
            if value:return value
            sleep(.025)
        raise TimeoutError(scenario)

    def category(h,label):
        return any(gui.GetWindowText(k).startswith(tuple(x+":" for x in data16.LABELS[label]))
                   for k in ui.children(h) if ui.cls(k)=="Static" and win.visible(k))

    def issue(h,cmd):
        owner(h)
        if screen and gui.GetForegroundWindow()!=h:raise RuntimeError("lost foreground")
        if not cmd or not win.post(h,0x111,cmd,0):
            raise RuntimeError("no menu command")

    def open_module(name):
        owner(source)
        if any(t.startswith(name+" - ") for _,t in frames()):
            raise RuntimeError("already open")
        issue(source,menu_item(source,name))
        def ready():
            for h,t in frames():
                if t.startswith(name+" - ") and responsive(h,t) and (
                        not screen or win.map_caption(t)=="seed.sc2map" or t==name+" - StarCraft II Editor"):
                    if name=="Data" and not category(h,"Units"):continue
                    owner(h)
                    return h
        return until(ready)

    def panel(h):
        # Record actual visibility and sizes, not opaque window handles.
        result=[]
        for k in ui.children(h):
            kind=ui.cls(k)
            if kind not in ("SysTreeView32","SysListView32","Scintilla"):continue
            owner(k)
            msg={"SysTreeView32":0x1105,"SysListView32":0x1004,"Scintilla":2006}[kind]
            result.append([ui.control_id(k),kind,bool(win.visible(k)),ui.tree_message(k,msg)])
        return sorted(result)

    def sample(h,ident):
        owner(h)
        k=unique(h,ident,"SysListView32")
        return data16.verify_list(k)

    def select_data(h):
        table=unique(h,1025,"SysListView32")
        if ui.tree_message(unique(h,18,"Edit"),14):
            raise ValueError("unexpected filter")
        rows=sample(h,1025)
        # A category can restore its own XML mode. Include the transition to
        # Table View in both arms. Never send text or commit an XML edit.
        if any(ui.control_id(k)==2029 and win.visible(k) for k in ui.children(h)):
            issue(h,data16.find_command(h,"Table View"))
            until(lambda:responsive(h,ui.caption(h)) and
                  any(ui.control_id(k)==2025 and win.visible(k) for k in ui.children(h)),15)
        view=ui.NativeTree(table).access
        label=view.accName[1]
        if not label:raise ValueError("blank object")
        owner(table)
        view.accSelect(2,1)
        def selected():
            if not responsive(h,ui.caption(h)):return
            if (ui.tree_message(table,0x1032)!=1 or
                ui.tree_message(table,0x100c,-1,2)!=0):return
            fields=[k for k in ui.children(h) if ui.control_id(k)==2025 and win.visible(k) and ui.cls(k)=="SysListView32"]
            return len(fields)==1 and ui.tree_message(fields[0],0x1004)>0
        try:until(selected,12)
        except TimeoutError:
            raise ValueError(("missing field panel",panel(h)))
        return [rows,data16.digest([label]),sample(h,2025)]

    if scenario in CATEGORIES:
        t=clock()
        h=open_module("Data")
        initial=sample(h,1025)
        record("Data",clock()-t,initial,"read-list")
        data16.LABELS.setdefault(scenario,(scenario,))
        cmd=data16.find_command(h,scenario)
    with profile(folder,etw):
        begin=data16.cycles(source)
        qpc=c.c_longlong()
        c.windll.kernel32.QueryPerformanceCounter(c.byref(qpc))
        begin_qpc=qpc.value
        tick64=c.windll.kernel32.GetTickCount64
        tick64.restype=c.c_ulonglong
        action_start=tick64()
        start=clock()
        if scenario in CATEGORIES:
            issue(h,cmd)
            until(lambda:responsive(h,ui.caption(h)) and category(h,scenario))
        else:
            h=open_module(scenario)
        reply=clock()-start
        owner(h)
        was_xml=any(ui.control_id(k)==2029 and win.visible(k) for k in ui.children(h))
        if scenario in ("UI","Triggers"):
            tree=unique(h,18,"SysTreeView32")
            evidence=verify_tree(tree,guard=check)
            caret=ui.tree_message(tree,0x110a,9)
            selected=ui.NativeTree(tree).label(caret)
            if not selected:raise ValueError("empty selected node")
            evidence.append(data16.digest([selected]))
        else:
            evidence=select_data(h)
        until(lambda:responsive(h,ui.caption(h)))
        controls=panel(h)
        evidence.append(controls)
        frame=screen(h) if screen else None
        elapsed=clock()-start
        action_end=tick64()
        c.windll.kernel32.QueryPerformanceCounter(c.byref(qpc))
        cycles=data16.cycles(source)-begin
        sleep(.2)
        owner(h)
        if controls!=panel(h) or not responsive(h,ui.caption(h)):
            raise ValueError("content changed after action")
        if scenario in ("Triggers","UI"):
            if ui.tree_message(tree,0x110a,9)!=caret:raise ValueError("tree selection lost")
            if scenario=="UI" and not any(i==19 and visible and n for i,_,visible,n in controls):
                raise ValueError("empty Layout document")
            if scenario=="Triggers" and not {18,28,38}<=set(k[0] for k in controls):
                raise ValueError("missing Trigger panels")
        elif sample(h,2025)!=evidence[2] or sample(h,1025)!=evidence[0]:
            raise ValueError("selection changed")
        record(scenario,elapsed,evidence,"priority-action",reply=round(reply,5),
               action_ticks=[action_start,action_end],presentation=frame,xml_before=was_xml,qpc_start=begin_qpc,qpc_end=qpc.value,cycles=cycles,tid=win.get_pid(h,None),since_command=round(clock()-start,5))
        return h
