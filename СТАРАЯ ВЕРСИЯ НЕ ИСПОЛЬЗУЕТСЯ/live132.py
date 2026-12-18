"""One isolated real Editor session with a disposable copy. No input desktop switch."""
from pathlib import Path
import sys,os,time,shutil,hashlib,ctypes as c
import re
from bench_visible import desktop_name
import modules as m
import picker_windows as ui
import win32api,win32event
from warm_windows import menu_item
from direct_open import command
from time import perf_counter as clock
ROOT=Path(__file__).resolve().parent
if __name__=="__main__":
    if len(sys.argv)!=3 or not re.fullmatch(r"[a-z0-9-]+",sys.argv[1]) or sys.argv[2] not in ("stock","base","accel","fill","burst","counts","assets","plain"):
        raise SystemExit("Use a new label followed by stock, base, accel, fill, burst, counts, assets or plain")
    directory=ROOT/".work"/"real132"/sys.argv[1]
def note(*args):
    with (directory/"trace.txt").open("a",encoding="utf8") as f: print(*args,file=f)
def counts(h):
    rows=[]
    controls=ui.children(h)
    for k in controls:
        cls=ui.cls(k)
        msg={"SysTreeView32":0x1105,"SysListView32":0x1004}.get(cls)
        if msg:
            v=c.c_size_t()
            if m.send_timeout(k,msg,0,0,2,100,c.byref(v)):
                rows.append([ui.control_id(k),v.value])
    return len(controls),rows
import toolkit
from contextlib import contextmanager
release=os.getenv("SC2_LAB_RELEASE")=="1"
toolkit.SDK=ROOT/".work/sdk-lab15" if release else ROOT.parent/".work/sdk-launch-v7"

@contextmanager
def extension(pid,h,library_override=None):
    if sys.argv[2] in ("stock","base","plain"):
        yield
        return
    if sys.argv[2]=="burst":
        from open_cpu import opening_cpu
        from counters import snapshot
        schedule={}
        with opening_cpu(pid,snapshot(pid)["created"],True,schedule):
            yield
        note("schedule",schedule)
        return
    if ui.pid_of(h)!=pid:raise RuntimeError("Wrong worker")
    library=ROOT/"bin/SC2EditorCatalog.dll" if release else ROOT/".work/live-native/ready.dll"
    if release and os.getenv("SC2_LAB_REFERENCE")=="14":
        library=ROOT/".work/unpacked14/bin/SC2EditorCatalog.dll"
        if hashlib.sha256(library.read_bytes()).hexdigest()!="1ca5c65d639feb1ae8571a6c4e9b49ee871f901fac57f96a81c73c1481085448":
            raise ValueError("Reference DLL mismatch")
    if library_override is not None:library=library_override
    note("dll",hashlib.sha256(library.read_bytes()).hexdigest())
    dll=c.WinDLL(str(library))
    hook=m.api("SetWindowsHookExW",m.w.HANDLE,c.c_int,c.c_void_p,m.w.HMODULE,m.w.DWORD)
    remove=m.api("UnhookWindowsHookEx",m.w.BOOL,m.w.HANDLE)
    if sys.argv[2] in ("fill","counts","assets","plain"):
        token=hook(5,dll.EditorLayoutTest,dll._handle,m.get_pid(h,None))
    else:
        token=hook(5,dll.EditorCatalogCreated,dll._handle,m.get_pid(h,None))
    if not token:raise c.WinError(c.get_last_error())
    commands=None
    try:
        if os.getenv("SC2_LAB_COMMANDS")=="1" and hasattr(dll,"EditorCommands16"):
            commands=hook(3,dll.EditorCommands16,dll._handle,m.get_pid(h,None))
            if not commands:raise c.WinError(c.get_last_error())
            note("commands",True)
        yield
    finally:
        if commands:remove(commands)
        remove(token)

def responsive(h,t):
    v=c.c_size_t()
    return m.visible(h) and m.enabled(h) and m.send_timeout(h,0,0,0,2,70,c.byref(v)) and ui.caption(h)==t
def measure(pid,desk,started):
    path=Path("Seed.SC2Map")
    note("start",pid)
    proc=win32api.OpenProcess(0x100000,False,pid)
    try:
        def frames():
            return m.frames(desk,pid,menu_only=False)
        def wait(name,start):
            deadline=start+90
            while clock()<deadline:
                if win32event.WaitForSingleObject(proc,20)==0:raise ValueError("exit")
                for h,t in frames():
                    if not (t.startswith(name+" - ") and (m.map_caption(t)==path.name.casefold() or t==name+" - StarCraft II Editor")):continue
                    if not responsive(h,t):continue
                    reply=clock()-start
                    data=counts(h)
                    ready=clock()-start
                    time.sleep(.16)
                    if responsive(h,t) and counts(h)==data and data[0]:
                        note(name,round(reply,4),round(ready,4),data)
                        return h
            note("timeout",name,[(ui.cls(h),t.split(" - ")[0][:30],m.active_frame(h)) for h,t in frames()])
            raise ValueError(name)
        base=wait("Text",started)
        with extension(pid,base):
            active=base
            for name in ("Triggers","Data","UI","Cutscenes","Import","AI","Overview Manager","Terrain"):
                if sys.argv[2] in ("counts","assets","plain") and name!="Cutscenes":continue
                if sys.argv[2] in ("fill","base","burst","counts","assets","plain") and name=="Import":break
                time.sleep(.25)
                candidates=[(h,t) for h,t in frames() if h==active and m.get_menu(h)]
                if len(candidates)!=1:raise RuntimeError("no active frame")
                active,title=candidates[0]
                if not responsive(active,title):raise RuntimeError("busy")
                item=menu_item(active,name)
                if not item:
                    note("unavailable",name)
                    continue
                note("command",name,"exists",any(t.startswith(name+" - ") for _,t in frames()))
                start=clock()
                if ui.pid_of(active)!=pid or not m.post(active,0x111,item,0):raise RuntimeError("post")
                active=wait(name,start)
                if name=="Cutscenes" and sys.argv[2] in ("plain","assets"):
                    trees=[k for k in ui.children(active) if ui.cls(k)=="SysTreeView32" and ui.control_id(k)==25]
                    assert len(trees)==1 and m.visible(trees[0])
                    tree=ui.NativeTree(trees[0])
                    route=[]
                    # Pick a genuinely closed folder with a child rather than
                    # the default selection that may already be visible.
                    def closed_folder(parent=0,depth=0):
                        for item in tree.children(parent):
                            if not next(tree.children(item),0):
                                continue
                            if not ui.tree_message(tree.tree,0x1127,item,32)&32:
                                return item
                            if depth<5:
                                nested=closed_folder(item,depth+1)
                                if nested:return nested
                    node=closed_folder()
                    assert node
                    note("closed-folder",True)
                    for level in range(8):
                        route.append(tree.label(node))
                        child=next(tree.children(node),0)
                        if not child:break
                        ui.tree_message(tree.tree,0x1102,2,node)
                        assert ui.tree_message(tree.tree,0x1127,node,32)&32
                        node=child
                    assert len(route)>1 and all(route) and not next(tree.children(node),0)
                    ui.tree_message(tree.tree,0x110B,9,node)
                    assert ui.tree_message(tree.tree,0x110A,9)==node and responsive(active,ui.caption(active))
                    note("selection",len(route),hashlib.sha256(repr(route).encode()).hexdigest())
                    if os.getenv("SC2_TEST_FILTER")=="1":
                        full=ui.tree_message(tree.tree,0x1105)
                        for query in ("Marine",""):
                            ui.cutscene_filter(pid,active,query)
                            deadline=clock()+20
                            while clock()<deadline:
                                time.sleep(.2)
                                total=ui.tree_message(tree.tree,0x1105)
                                if (0<total<full if query else total==full) and responsive(active,ui.caption(active)):
                                    time.sleep(.3)
                                    if ui.tree_message(tree.tree,0x1105)==total:break
                            else:raise RuntimeError("filter did not settle")
                            note("filter" if query else "restored",total)
                            if query:
                                deadline=clock()+180
                                items=list(ui.tree_rows(tree,lambda:clock()>deadline))
                                assert len(items)==total
                                note("filtered-digest",hashlib.sha256(repr([(t,b) for _,t,b in items]).encode()).hexdigest())
                                match=next(i for i,s,b in items if not b and "marine" in s.casefold())
                                ui.tree_message(tree.tree,0x110B,9,match)
                                assert ui.tree_message(tree.tree,0x110A,9)==match
                            else:
                                assert closed_folder() and ui.tree_message(tree.tree,0x1105)==full
    finally:
        proc.Close()

@contextmanager
def worker_desktop(result):
    identity=result["instanceId"]
    if not re.fullmatch(r"\{[0-9a-fA-F-]{36}\}",identity):
        raise ValueError("Invalid worker identity")
    name="SC2Native-"+identity
    # Request DESKTOP_HOOKCONTROL for this specific test desktop.
    d=m.open_desk(name,0,False,0xc1|0x8|0x2)
    if not d: raise c.WinError(c.get_last_error())
    original=m.thread_desk(m.kernel.GetCurrentThreadId())
    try:
        if not m.set_desk(d): raise c.WinError(c.get_last_error())
        assert desktop_name(d)==name
        yield d
    finally:
        m.set_desk(original)
        m.close_desk(d)

def run(origin=None, index_path=None, *, backend='vulkan', expose_worker=False):
    if not toolkit.local_sdk():raise RuntimeError("Missing laboratory SDK")
    directory.mkdir(parents=True)
    if origin is None:origin=ROOT.parent/".work/fixtures/DustlineJunction.SC2Map"
    copy=directory/origin.name
    shutil.copyfile(origin,copy)
    digest=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
    assert digest(origin)==digest(copy)
    from catalog_launch import compatibility,control_defaults
    exe=Path(command(copy,"Text")[0])
    if compatibility(exe)!="compatible":raise RuntimeError("Unsupported editor")
    os.environ["SC2_LAB_BUILTIN"]="0"
    os.environ["SC2_ACCEL_CATALOG"]="1" if release and sys.argv[2]=="assets" else "0"
    if sys.argv[2] not in ("stock","base","plain"):
        os.environ["SC2_ASSET_INDEX"]=str(index_path or directory.parent/("assets15final.dat" if release else "assets14.dat"))
        os.environ["SC2_TRAFFIC"]=str(directory/"ops.txt")
        control_defaults(os.environ)
        os.environ.update(SC2_CATALOG_LOG=str(directory/"native.log"),SC2_LAB_CATALOG="1",SC2_ACCEL_CATALOG_HOST=str(exe),SC2_V13_MARKS=str(directory/"events.csv"))
    with toolkit.worker() as (call,session):
        started=clock()
        result=call("/editor/start",dict(template=str(copy),render_backend=backend,startup_module="text",view_only=True))
        if result["renderBackend"]!=backend:raise RuntimeError("Renderer mismatch")
        note("launched",clock()-started)
        with worker_desktop(result) as desk:
            if expose_worker:measure(result["pid"],desk,started,call)
            else:measure(result["pid"],desk,started)
    note("closed",digest(origin)==digest(copy))

if __name__=="__main__":
    run()
