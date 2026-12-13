"""Notify Tk through a single registered command. Results stay in the Python queue."""
import os
import queue
import threading
import tkinter as tk

def _thread_cleanup():
    """Use only the already-loaded runtime of the bundled threaded Tcl 8.6."""
    if tk.TclVersion!=8.6:
        return None
    import ctypes as c
    get=c.WinDLL("kernel32").GetModuleHandleW
    get.argtypes=[c.c_wchar_p]
    get.restype=c.c_void_p
    name="tcl86t.dll"
    handle=get(name)
    if not handle:
        return None
    finish=c.CDLL(name,handle=handle).Tcl_FinalizeThread
    finish.argtypes=[]
    finish.restype=None
    return finish


class Inbox(queue.SimpleQueue):
    active=set()

    def __init__(self,root,callback,policy):
        super().__init__()
        self.root=root
        self.callback=callback
        self.policy=policy
        self.owner=threading.get_ident()
        self.pending=False
        self.closed=False
        self.enabled=False
        self.posts=self.failures=self.signals=0
        self.signal=threading.Event()
        self.lock=threading.Lock()
        self.worker=None
        self.command=None
        self.cleanup=_thread_cleanup()
        if not self.cleanup or not int(root.tk.call("set","tcl_platform(threaded)")):
            return
        self.command=root.register(self.deliver)
        self.worker=threading.Thread(target=self._serve,daemon=True,name="Tk-result-notification")
        try:
            self.worker.start()
        except RuntimeError:
            root.deletecommand(self.command)
            self.command=None
            self.worker=None
            return
        self.enabled=True
        self.active.add(self)

    def put(self,item,block=True,timeout=None):
        with self.lock:
            if self.closed:
                return
            super().put(item)
            if self.enabled and not self.pending:
                self.pending=True
                self.posts+=1
                self.signal.set()

    def _serve(self):
        try:
            self._notify()
        finally:
            # Release Tcl's per-sender wait event before this dedicated thread
            # exits. Never run this on Tk's owner or a reusable pool thread.
            self.cleanup()

    def _notify(self):
        # A worker producing results never waits for Tcl. This one notifier
        # only queues an existing command through threaded Tk's dispatcher.
        while True:
            self.signal.wait()
            self.signal.clear()
            if self.closed:
                return
            try:
                self.root.tk.call("after","idle" if self.policy=="idle" else 0,self.command)
            except (RuntimeError,tk.TclError):
                with self.lock:
                    self.pending=False
                    self.enabled=False
                    self.failures+=1
                return

    def deliver(self):
        with self.lock:
            self.pending=False
            if self.closed:
                return
        self.signals+=1
        if not self.empty():
            self.callback()

    def close(self,done=None):
        if threading.get_ident()!=self.owner:
            raise RuntimeError("Only the UI thread may close a Tk queue")
        with self.lock:
            if self.closed:
                return
            self.closed=True
            self.enabled=False
            self.signal.set()
        while not self.empty():
            self.get_nowait()
        def finish():
            if self.worker and self.worker.is_alive():
                self.root.after(1,finish)
                return
            if self.command:
                self.root.tk.call("after","cancel",self.command)
                self.root.deletecommand(self.command)
            self.active.discard(self)
            self.root=self.callback=self.command=None
            if done:done()
        finish()


def inbox(root,callback):
    policy=os.getenv("SC2_ACCEL_DELIVERY","timer")
    if policy in ("idle","timer"):
        try:
            return Inbox(root,callback,policy)
        except (AttributeError,OSError,RuntimeError,tk.TclError,ValueError):
            pass
    return queue.SimpleQueue()
