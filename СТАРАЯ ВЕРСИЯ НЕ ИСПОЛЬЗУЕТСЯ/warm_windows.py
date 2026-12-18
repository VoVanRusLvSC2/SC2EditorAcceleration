"""One-shot module preparation in a newly launched Editor. No input simulation."""
import ctypes as c
from ctypes import wintypes as w
from pathlib import PureWindowsPath
import time
import os
from direct_open import FLAGS

import modules as win
from session13 import ALIASES

MODULES=("UI","Triggers","Data","Terrain")


def warm_order(initial, names=None):
    if initial not in FLAGS:
        raise ValueError("Неизвестная начальная вкладка.")
    values=(MODULES if initial in MODULES else (initial,)) if names is None else tuple(x.strip() for x in names.split(","))
    if not values or any(x not in FLAGS for x in values):
        raise ValueError("Неизвестное имя вкладки в SC2_ACCEL_WARM_MODULES.")
    pending=list(dict.fromkeys(x for x in values if x!=initial))
    return pending+[initial] if pending else []


def menu_item(frame,name):
    """Match only enabled, unique leaf commands in the current window's Modules menu."""
    if name not in FLAGS:
        return None
    bar=win.get_menu(frame)
    choices=[]
    for i in range(win.count(bar)):
        if win.caption(bar,i).casefold() not in ("module","modules","модуль","модули"):
            continue
        menu=win.submenu(bar,i)
        for j in range(win.count(menu)):
            if (not win.submenu(menu,j) and not win.flags(menu,j,0x400)&3
                    and (label:=win.caption(menu,j)) and ALIASES.get(label,label)==name):
                ident=win.command(menu,j)
                if 0<ident<0xffff:
                    choices.append(ident)
    return choices[0] if len(choices)==1 else None


class WarmWindows:
    """Pumped by the picker. Never queue a second command behind an unresolved first one."""
    def __init__(self,pid,document,initial,names=None,*,clock=time.monotonic,log=lambda *a,**k:None):
        self.pid=pid
        self.path=PureWindowsPath(document)
        self.initial=initial
        self.todo=warm_order(initial,names)
        self.expected=initial
        self.previous=None
        self.clock=clock
        self.started=clock()
        self.until=self.started+300
        self.settle=None
        self.completed=[]
        self.log=log
        self.reason=None if self.todo else "empty"
        self.handles={}
        self.measure=False
        self.sample=None
        self.quick=os.getenv("SC2_V11_FAST_WARM")=="1"

    def stop(self,reason="cancelled"):
        if not self.reason:
            self.reason=reason
            self.log("warm-finished",pid=self.pid,reason=reason,elapsed=self.clock()-self.started,
                     completed=self.completed.copy())

    def accepts(self,title):
        if win.map_caption(title)!=self.path.name.casefold():
            return False
        raw=title.partition(" - [")[2].removesuffix("] - StarCraft II Editor").split(" > ",1)[0]
        path=PureWindowsPath(raw)
        # Editor may shorten long paths in the caption.
        return (not self.path.is_absolute() or not path.is_absolute()
                or "..." in path.parts or path==self.path)

    def tick(self,desk,guard):
        """guard checks the owned foreground, pointer capture and last input before every post."""
        if self.reason:
            return
        now=self.clock()
        if now>=self.until:
            self.stop("timeout")
            return
        windows=win.frames(desk,self.pid)
        docs=[(h,t) for h,t in windows if win.map_caption(t)]
        if any(not self.accepts(t) for _,t in docs):
            self.stop("document-changed")
            return
        if self.measure and docs and self.completed:
            from session13 import module_name
            docs.extend((h,t) for h,t in windows if not win.map_caption(t)
                        and module_name(t) in ("AI","Terrain") and t.count(" - ")==1)
        active=[(h,t) for h,t in docs if win.active_frame(h)]
        if len(active)!=1:
            self.settle=None
            if len(active)>1:
                self.stop("ambiguous")
            return
        frame,title=active[0]
        current=title.partition(" - ")[0]
        current=ALIASES.get(current,current)
        if current!=self.expected:
            if self.quick:
                self.settle=None
            if current!=self.previous:
                self.stop("module-changed")
            return
        if not guard(frame):
            self.stop("interrupted")
            return
        if self.handles.get(current,frame)!=frame:
            self.stop("window-changed")
            return
        # Permit early dispatch only after two stable replies. Once the normal
        # grace period has expired, use the standard single response check so
        # busy windows never need an extra polling cycle.
        if self.measure:
            # First successful reply is timed separately from the stability check.
            if not win.responsive_document(frame,title):
                self.settle=None
                return
            if self.settle and self.settle[:2]==(frame,title) and self.clock()-self.settle[2]<.15:
                return
            data=self.sample(frame,current) if self.sample else ()
            if data is None:
                self.settle=None
                return
            if not self.settle or self.settle[:2]!=(frame,title) or self.settle[3]!=data:
                self.settle=(frame,title,self.clock(),data)
                return
            now=self.settle[2]
            self.log("window-content",module=current,counts=data)
        elif (self.settle is None or self.settle[0]!=frame
                or (self.quick and self.settle[2]!=title)):
            self.settle=(frame,now+(.15 if self.completed else .35),title,None)
        if not self.measure:
            _,deadline,_,confirm=self.settle
            if now<deadline:
                if not self.quick or (confirm is not None and now<confirm):
                    return
                replied=win.responsive_document(frame,title)
                if not replied or confirm is None:
                    self.settle=(frame,deadline,title,self.clock()+.065 if replied else None)
                    return
            elif not win.responsive_document(frame,title):
                return
        self.handles[current]=frame
        if not self.completed or self.completed[-1]!=current:
            self.completed.append(current)
            self.log("warm-ready",pid=self.pid,module=current,elapsed=now-self.started)
        if self.measure:
            from session13 import module_name
            while self.todo:
                name=self.todo[0]
                exists=any(module_name(t)==name for _,t in docs)
                if not exists and menu_item(frame,name):
                    break
                self.log("skip",module=self.todo.pop(0),reason="already-open" if exists else "unavailable")
        if not self.todo:
            self.stop("complete")
            return
        target=self.todo[0]
        ident=menu_item(frame,target)
        if not ident:
            self.stop("unavailable")
            return
        # The menu can change while enumerating it. Revalidate ownership, focus,
        # full caption and the requested command immediately before dispatch.
        owner=w.DWORD()
        win.get_pid(frame,c.byref(owner))
        current_windows=win.frames(desk,self.pid)
        if (owner.value!=self.pid or not win.enabled(frame) or not win.visible(frame)
                or (frame,title) not in current_windows or not win.active_frame(frame)
                or any(win.map_caption(t) and not self.accepts(t) for _,t in current_windows)
                or menu_item(frame,target)!=ident or not guard(frame)):
            self.stop("interrupted")
            return
        if self.measure:
            now=self.clock()
        if not win.post(frame,0x111,ident,0):
            self.stop("rejected")
            return
        self.log("warm-command",pid=self.pid,module=target,elapsed=now-self.started)
        self.previous,self.expected=current,self.todo.pop(0)
        self.settle=None
        self.until=now+180
