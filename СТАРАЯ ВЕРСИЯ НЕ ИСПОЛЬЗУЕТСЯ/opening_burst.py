"""Temporary Above Normal for startup and the first opening of each launch module."""
from contextlib import contextmanager
import os
import threading

from catalog_launch import record
from direct_open import FLAGS
from counters import snapshot
from open_cpu import opening_cpu

NAMES=tuple(FLAGS)


class FirstOpen:
    """A single worker owns restoration even if Tk is busy or a module never becomes ready."""
    def __init__(self,pid,created,*,timeout=150):
        self.pid,self.created,self.timeout=pid,created,timeout
        self.condition=threading.Condition()
        self.closed=False
        self.expected=None
        self.seen=set()
        self.serial=0
        self.thread=threading.Thread(target=self._serve,daemon=True,name="first-open-priority")
        self.thread.start()

    def begin(self,name):
        with self.condition:
            if self.closed or name in self.seen or name not in NAMES:
                return
            self.seen.add(name)
            self.serial+=1
            self.expected=name
            record("priority-request",module=name)
            self.condition.notify_all()

    def end(self,name=None):
        with self.condition:
            if name is None or self.expected==name:
                if name is not None:
                    record("first-open-complete",module=name)
                self.expected=None
                self.condition.notify_all()

    def observe(self,title,ready=False):
        name,sep,_=title.partition(" - ")
        if name in NAMES and sep:
            if ready:
                self.end(name)
            else:
                self.begin(name)

    def log(self,event,**details):
        if event=="warm-command":
            self.begin(details["module"])
        elif event=="warm-ready":
            self.end(details["module"])
        elif event=="warm-finished":
            self.end()
        record(event,**details)

    def _serve(self):
        while True:
            with self.condition:
                self.condition.wait_for(lambda:self.closed or self.expected is not None)
                if self.closed:
                    return
                name,serial=self.expected,self.serial
            schedule={}
            try:
                with opening_cpu(self.pid,self.created,True,schedule):
                    record("first-open-priority",module=name,priority=schedule["during"])
                    with self.condition:
                        if not self.condition.wait_for(
                            lambda:self.closed or self.serial!=serial or self.expected!=name,self.timeout):
                            self.expected=None
            except Exception as exc:
                record("first-open-priority-unavailable",reason=type(exc).__name__)
                return
            finally:
                record("priority-end",module=name)
                if "after" in schedule and schedule["after"]==schedule.get("original"):
                    record("priority-restored",module=name,priority=schedule["after"])
                record("first-open-priority-end",module=name,settings=schedule)

    def close(self):
        with self.condition:
            self.closed=True
            self.condition.notify_all()
        self.thread.join()


@contextmanager
def temporary_priority(pid,initial):
    task=None
    if (initial in NAMES and os.getenv("SC2_ACCEL_BOOST_OPEN","1")=="1"
            and os.getenv("SC2_V11_PRIORITY")!="0"):
        try:
            state=snapshot(pid)
            if state:
                task=FirstOpen(pid,state["created"])
                task.begin(initial)
        except (OSError,ValueError,RuntimeError) as exc:
            record("first-open-priority-unavailable",reason=type(exc).__name__)
    try:
        yield task
    finally:
        if task:
            task.close()
