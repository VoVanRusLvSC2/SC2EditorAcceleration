"""Temporarily widen CPython's first collection threshold for a row-building burst."""
import gc
import os
import sys
import threading
from contextlib import contextmanager

_lock=threading.RLock()
_depth=0
_tuned=None
_original=None

@contextmanager
def building():
    # Keep user settings, debug leak checks and alternate runtimes intact.
    global _depth,_tuned,_original
    requested=os.getenv("SC2_ACCEL_BUILD_GC","65536")
    owned=False
    if requested in ("4096","16384","65536") and sys.implementation.name=="cpython":
        with _lock:
            if _depth:
                _depth+=1
                owned=True
            elif gc.isenabled() and not gc.get_debug() and gc.get_threshold()==(700,10,10):
                _original=gc.get_threshold()
                _tuned=(int(requested),*_original[1:])
                gc.set_threshold(*_tuned)
                _depth=1
                owned=True
    try:
        yield
    finally:
        if owned:
            with _lock:
                _depth-=1
                if _depth==0:
                    if gc.get_threshold()==_tuned:
                        gc.set_threshold(*_original)
                    _original=_tuned=None
