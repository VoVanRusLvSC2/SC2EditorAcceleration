"""One-shot module preparation in a newly launched Editor. No input simulation."""
import ctypes as c
from ctypes import wintypes as w
from pathlib import PureWindowsPath
import time

import modules as win

MODULES=("UI","Triggers","Data","Terrain")


def warm_order(initial, names=None):
    if initial not in MODULES:
        raise ValueError("Для прогрева выберите Terrain, Data, UI или Triggers.")
    values=MODULES if names is None else tuple(x.strip() for x in names.split(","))
    if not values or any(x not in MODULES for x in values):
        raise ValueError("SC2_ACCEL_WARM_MODULES принимает UI, Triggers, Data, Terrain через запятую.")
    pending=list(dict.fromkeys(x for x in values if x!=initial))
    return pending+[initial] if pending else []


def menu_item(frame,name):
    """Match only enabled, unique leaf commands in the current window's Modules menu."""
    if name not in MODULES:
        return None
    bar=win.get_menu(frame)
    choices=[]
    for i in range(win.count(bar)):
        if win.caption(bar,i).casefold() not in ("module","modules","модуль","модули"):
            continue
        menu=win.submenu(bar,i)
        for j in range(win.count(menu)):
            if (not win.submenu(menu,j) and not win.flags(menu,j,0x400)&3
                    and win.caption(menu,j)==name):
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
        active=[(h,t) for h,t in docs if win.active_frame(h)]
        if len(active)!=1:
            self.settle=None
            if len(active)>1:
                self.stop("ambiguous")
            return
        frame,title=active[0]
        current=title.partition(" - [")[0]
        if current!=self.expected:
            if current!=self.previous:
                self.stop("module-changed")
            return
        if not guard(frame):
            self.stop("interrupted")
            return
        if self.handles.get(current,frame)!=frame:
            self.stop("window-changed")
            return
        # Wait for the active frame to settle, then require one confirmed response.
        # A busy editor may answer only one of several 50 ms probes.
        if self.settle is None or self.settle[0]!=frame:
            # Keep the initial document grace period. A later module has a
            # confirmed document and still must pass the response and focus checks.
            self.settle=(frame,now+(.15 if self.completed else .35))
            return
        if now<self.settle[1] or not win.responsive_document(frame,title):
            return
        self.handles[current]=frame
        if not self.completed or self.completed[-1]!=current:
            self.completed.append(current)
            self.log("warm-ready",pid=self.pid,module=current,elapsed=now-self.started)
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
        if not win.post(frame,0x111,ident,0):
            self.stop("rejected")
            return
        self.log("warm-command",pid=self.pid,module=target,elapsed=now-self.started)
        self.previous,self.expected=current,self.todo.pop(0)
        self.settle=None
        self.until=now+180
