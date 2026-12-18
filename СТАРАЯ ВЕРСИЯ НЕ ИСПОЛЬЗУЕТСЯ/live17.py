"""Single use private Editor driver. Run via bench17.py, never attach to a user session."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import sys
import time
from time import perf_counter as clock
import win32gui as gui
import ctypes as c

import catalog_launch
import counters
import data16
import live16
from live16 import lab, ui, m, responsive, counts, menu_item
from load16 import Background, LIMIT
from direct_open import FLAGS

CATEGORIES = ("Actors","Effects","Abilities","Behaviors","Models","Weapons","Validators","Units")
DEFAULT = ("Triggers","UI","Data","Import","AI","Overview Manager","Cutscenes","Terrain")


def menu_lines(menu, path=()):
    for i in range(m.count(menu)):
        label = m.caption(menu,i)
        sub = m.submenu(menu,i)
        if sub:
            yield from menu_lines(sub, path+(label,))
        elif label:
            yield [*path,label,m.command(menu,i),int(m.flags(menu,i,0x400)&3)]


def run(args):
    from priority17 import first_use, CATEGORIES as TARGETS
    opening=args.variant.startswith("v018+")
    if opening or getattr(args,"workflow018",False):
        import acceleration018 as v18
        v18.confirmed()
    if getattr(args,"workflow018",False):
        if args.scenario or args.open_map or args.actions or args.etw or args.reopen or args.browse or args.console:
            raise ValueError("use a dedicated workflow")
        if sorted(args.modules)!=["Data","Triggers","UI"]:
            raise ValueError("expected one opening of each priority window")
    if args.scenario:
        args.modules=["Data" if args.scenario in TARGETS else args.scenario]
    if args.open_map:
        if args.scenario or args.actions or args.reopen or args.browse or args.console:
            raise ValueError("use a separate map opening workflow")
        args.modules=["Triggers"]
    folder = args.folder.resolve()
    lab.directory = folder
    lab.toolkit.SDK = lab.ROOT/".work/sdk-lab15"
    lab.toolkit.CACHE = folder.parent/"toolkit"
    lab.release = True
    dll = None
    if args.variant.startswith(("v17","v018+")):
        dll = args.dll.resolve(strict=True)
        catalog_launch.LIBRARY = dll
    os.environ.update(SC2_LAB_COMMANDS="1",SC2_LAB_NORMAL="1")
    if dll:
        from acceleration17 import settings
        features=args.variant.split("+")[1:]
        if opening:
            if not (args.workflow018 or args.scenario) or not dll.samefile(v18.DLL):
                raise ValueError("use the dedicated 0.18 workflow")
            os.environ.update(v18.settings(features,args.workers,args.etw))
        elif features==["browse"]:
            # Replay the rejected native-tail pilot, laboratory only.
            os.environ.update(settings([]))
            os.environ["SC2_V17_BROWSE"]="1"
        else:
            os.environ.update(settings(features))
    sys.argv = ["live17",folder.name,"assets" if dll or args.variant=="v16" else "plain"]
    path = args.map.resolve(strict=True)
    with path.open('rb') as f:
        identity = hashlib.file_digest(f,'sha256').hexdigest()
    result = dict(variant=args.variant, editor=catalog_launch.SUPPORTED, map=path.name, digest=identity,
                  modules=args.modules, desktop="isolated-"+args.backend, cache="OS unmanaged / new profile",
                  samples=[], complete=False, valid=False, actions=args.actions, reopen=args.reopen,
                  browse_requested=args.browse,scenario=args.scenario)
    if opening:
        result.update(workers=args.workers,instrumented=bool(args.etw))
    def save():
        (folder/"run.json").write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding="utf8")
    bg = Background()
    bg.before()
    if bg.failure or bg.samples[0]>LIMIT:
        folder.mkdir(parents=True)
        result.update(load=bg.samples,error="background CPU")
        save()
        return 2

    def measure(pid,desk,started,worker=None):
        bg.attach(pid)
        def record(name,elapsed,evidence,kind,**extra):
            sample = dict(name=name,seconds=round(elapsed,5),evidence=evidence,check=kind,
                          process=counters.snapshot(pid),**extra)
            bg.checkpoint()
            result["samples"].append(sample)
            result["load"]=bg.samples
            save()
            print(name,sample["seconds"],kind,flush=True)

        def frames():
            return m.frames(desk,pid,menu_only=False)

        def wait(name,start,repeated=False):
            deadline=start+180
            while clock()<deadline:
                for h,title in frames():
                    if not title.startswith(name+" - "):
                        continue
                    if m.map_caption(title)!="seed.sc2map" and title!=name+" - StarCraft II Editor":
                        continue
                    if not responsive(h,title):
                        continue
                    reply=clock()-start
                    controls=counts(h)
                    if not controls[0]:
                        continue
                    if name=="Terrain" and not any(i==1442 and n>0 for i,n in controls[1]):
                        # On Dustline the transient brush panel has the same number
                        # of child windows as the final one, but lacks palette 1442.
                        continue
                    detail=controls
                    kind="stable-controls"
                    if name in ("UI","Triggers","Data","Cutscenes"):
                        ident={"Data":1025,"Cutscenes":25}.get(name,18)
                        cls="SysListView32" if name=="Data" else "SysTreeView32"
                        targets=[k for k in ui.children(h) if ui.control_id(k)==ident and ui.cls(k)==cls and m.visible(k)]
                        if len(targets)!=1 or not any(i==ident and n>0 for i,n in controls[1]):
                            continue
                        k=targets[0]
                        if name=="Data":
                            detail=data16.verify_list(k)
                            kind="read-list"
                        else:
                            detail=live16.verify_tree(k)
                            kind="select-tree"
                        controls=counts(h)
                    ready=clock()-start
                    time.sleep(.16)
                    if responsive(h,title) and counts(h)==controls:
                        record("Reopen "+name if repeated else name,ready,detail,kind,reply=round(reply,5))
                        return h
                time.sleep(.025)
            raise TimeoutError((name,[t.split(" - ")[0] for _,t in frames()]))

        base=wait("Text",started)
        with live16.scheduling(pid,base),lab.extension(pid,base,dll):
            if args.scenario:
                first_use(pid,frames,base,args.scenario,record,folder,args.etw)
                result["endToEnd"]=clock()-started
                return
            if getattr(args,"workflow018",False):
                for name in args.modules:
                    base=first_use(pid,frames,base,name,record,folder,False)
                result["endToEnd"]=clock()-started
                return
            for name in args.modules:
                if ui.pid_of(base)!=pid or any(t.startswith(name+" - ") for _,t in frames()):
                    raise ValueError("unexpected frame or already open "+name)
                result.setdefault("menus",{})[str(len(result["samples"]))]=list(menu_lines(m.get_menu(base)))
                save()
                item=menu_item(base,name)
                if not item:
                    raise RuntimeError("no enabled module "+name)
                start=clock()
                if not m.post(base,0x111,item,0):
                    raise RuntimeError("command failed")
                source=base
                base=wait(name,start)
                if args.reopen:
                    # Only the just-created, untouched frame of our private, view-only
                    # worker. Never send Close to the document or any existing session.
                    first=result["samples"][-1]
                    if (base==source or not gui.IsWindow(source) or ui.pid_of(source)!=pid
                            or ui.pid_of(base)!=pid or not ui.caption(base).startswith(name+" - ")
                            or not m.post(base,0x10,0,0)):
                        raise ValueError("unable to close "+name)
                    deadline=clock()+30
                    while gui.IsWindow(base) or any(t.startswith(name+" - ") for _,t in frames()):
                        if clock()>deadline:
                            raise TimeoutError("frame was hidden or close blocked "+name)
                        time.sleep(.05)
                    while True:
                        if not gui.IsWindow(source) or ui.pid_of(source)!=pid:
                            raise ValueError("source lost")
                        if responsive(source,ui.caption(source)):
                            repeat=menu_item(source,name)
                            if repeat:
                                break
                        if clock()>deadline:
                            raise TimeoutError("source unavailable after closing "+name)
                        time.sleep(.05)
                    start=clock()
                    if not m.post(source,0x111,repeat,0):
                        raise RuntimeError("repeat command failed")
                    base=wait(name,start,True)
                    if result["samples"][-1]["evidence"]!=first["evidence"]:
                        raise ValueError("changed after reopening "+name)
                if name=="Data" and args.actions:
                    data16.LABELS.update({n:(n,) for n in CATEGORIES if n not in data16.LABELS})
                    def action(label,t,*parts):
                        record(label,t,parts[:-2],"data-action",cycles=parts[-1])
                    data16.data_actions(base,pid,action,lambda k:ui.pid_of(k)==pid,responsive,CATEGORIES)
            if args.open_map:
                from map_open17 import measure_map
                measure_map(args.open_map,args.backend,pid,base,worker,record,folder)
            if args.console or args.browse:
                choices=[x[-2] for x in menu_lines(m.get_menu(base)) if x[:-2]==["Window","Console"] and not x[-1]]
                if len(choices)!=1 or ui.pid_of(base)!=pid:
                    raise RuntimeError("no Console command")
                before=set(frames())
                start=clock()
                if not m.post(base,0x111,choices[0],0):
                    raise RuntimeError("Console")
                while clock()-start<20:
                    fresh=[(h,t) for h,t in frames() if (h,t) not in before and responsive(h,t)]
                    if fresh:
                        break
                    time.sleep(.05)
                time.sleep(.4)
                for h,title in fresh:
                    controls=[[ui.cls(k), ui.control_id(k),gui.GetWindowText(k)[:80]]
                              for k in ui.children(h) if m.visible(k)]
                    result["console"]=[title,controls,list(menu_lines(m.get_menu(h))) if m.get_menu(h) else []]
                    record("Console",clock()-start,[title,counts(h)],"survey")
                    if args.browse and title=="Console - StarCraft II Editor":
                        edit=gui.GetDlgItem(h,13)
                        enter=gui.GetDlgItem(h,14)
                        if (ui.cls(edit)!="RichEdit20W" or gui.GetWindowText(enter)!="Enter"
                                or any(ui.pid_of(k)!=pid for k in (edit,enter))):
                            raise RuntimeError("unexpected console layout")
                        command=c.create_unicode_buffer("browse")
                        if not m.send_timeout(edit,12,0,c.addressof(command),2,2000,c.byref(c.c_size_t())):
                            raise TimeoutError("console edit")
                        known=set(frames())
                        start=clock()
                        if not m.post(enter,0xf5,0,0):
                            raise RuntimeError("Enter")
                        while clock()-start<180:
                            found=[(k,t) for k,t in frames() if (k,t) not in known and responsive(k,t)
                                   and ui.cls(k)=='#32770' and t=='Archive Browser']
                            for k,t in found:
                                controls=counts(k)
                                if not any(i==17 and n>0 for i,n in controls[1]):
                                    continue
                                elapsed=clock()-start
                                time.sleep(.2)
                                if not responsive(k,t) or controls!=counts(k):
                                    continue
                                result["browse"]=[t,[[ui.cls(z),ui.control_id(z)] for z in ui.children(k) if m.visible(z)]]
                                tree=gui.GetDlgItem(k,17)
                                if not tree or ui.cls(tree)!="SysTreeView32" or ui.pid_of(tree)!=pid:
                                    raise ValueError("archive tree")
                                def select_archive(handle,node):
                                    if ui.pid_of(handle)!=pid or gui.GetDlgItem(k,17)!=handle:
                                        raise RuntimeError("archive owner")
                                    # Selection itself may synchronously load a preview.
                                    # Send once. A timeout is a failed trial, never a retry.
                                    answer=c.c_size_t()
                                    if not m.send_timeout(handle,0x110B,9,node,1,90000,c.byref(answer)) or not answer.value:
                                        raise TimeoutError("Archive selection")
                                evidence=live16.verify_tree(tree,select_archive)
                                deadline=clock()+30
                                while not responsive(k,t):
                                    if clock()>deadline:raise ValueError("unresponsive archive")
                                    time.sleep(.025)
                                def archive_state():
                                    if ui.pid_of(tree)!=pid or gui.GetDlgItem(k,17)!=tree:
                                        raise ValueError("archive replaced")
                                    listing=gui.GetDlgItem(k,18)
                                    if not listing or ui.cls(listing)!="SysListView32" or ui.pid_of(listing)!=pid:
                                        raise ValueError("archive file list")
                                    return [len(ui.children(k)),ui.tree_message(tree,0x1105),
                                            ui.tree_message(listing,0x1004)]
                                final=archive_state()
                                result["selected"]=[evidence,final]
                                save()
                                time.sleep(.2)
                                if final[1]!=evidence[0] or final!=archive_state() or not responsive(k,t):
                                    raise ValueError("changed archive")
                                evidence.append(final)
                                record("Browse",clock()-start,[t,controls,evidence],"select-tree",reply=elapsed)
                                return
                            time.sleep(.04)
                        raise TimeoutError("Browse")
                if not fresh:
                    raise RuntimeError("No console window")
    lab.measure=measure
    try:
        from profile17 import profile
        result["instrumented"]=args.etw or os.getenv("SC2_V17_DATA_AUDIT")=="1"
        with profile(folder.parent,args.etw and not args.scenario):
            lab.run(path, folder/'asset-test.dat' if dll else None, backend=args.backend,expose_worker=bool(args.open_map))
        result["complete"]=True
        trace=(folder/"trace.txt").read_text(encoding="utf8")
        result["valid"]=bg.valid and "closed True" in trace
        if sys.argv[2]=="assets":
            result["library"]=next(line.split()[1] for line in trace.splitlines() if line.startswith("dll "))
            log=folder/"native.log"
            result["valid"] &= ("commands True" in trace and log.is_file()
                                and "extension-ready" in log.read_text(encoding="utf8",errors="replace"))
            if dll and "archive" in features and args.browse:
                events=(folder/"events.csv").read_text(encoding="utf8")
                result["archive_verified"]=("archive17-built," in events and "scene-failure" not in events)
                result["valid"] &= result["archive_verified"]
    except Exception as exc:
        result["error"]=str(exc)
        raise
    finally:
        if folder.is_dir():
            save()
    return int(not result["valid"])


if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("folder",type=Path)
    p.add_argument("map",type=Path)
    p.add_argument("variant")
    p.add_argument("--dll",type=Path)
    from priority17 import SCENARIOS
    p.add_argument("--backend",choices=("legacy","vulkan"),default="vulkan")
    p.add_argument("--scenario",choices=SCENARIOS)
    p.add_argument("--etw",action="store_true")
    p.add_argument("--browse",action="store_true")
    p.add_argument("--open-map",type=Path)
    p.add_argument("--console",action="store_true")
    p.add_argument("--workflow018",action="store_true")
    p.add_argument("--workers",type=int,choices=(1,2,4,8,12),default=2)
    p.add_argument("--actions",action="store_true")
    p.add_argument("--reopen",action="store_true")
    p.add_argument("--modules",nargs="*",choices=tuple(FLAGS),default=DEFAULT)
    sys.exit(run(p.parse_args()))
