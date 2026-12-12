"""Share one SHA read of the launched archive between the two indexers."""
from concurrent.futures import Future
import os
import threading
import time

_lock=threading.Lock()
_warm=None


def _stamp(path):
    from model_catalog import source_stamp
    value=source_stamp(path)
    if (not isinstance(value,tuple) or len(value)!=6 or not value[1]
            or type(value[-1]) is not int or value[-1]<=0):
        return None
    return value


def index_key(path,locale):
    from core import fingerprint
    with _lock:
        item=_warm
    if item and item[0]==path and item[1]==locale and item[2]>time.monotonic():
        try:
            stamp,digest=item[3].result()
            if stamp and _stamp(path)==stamp:
                return digest
        except (OSError,ValueError,RuntimeError,ImportError):
            pass
    return fingerprint(path,locale)


def prime(path,locale="ruRU",*,log=lambda *a,**k:None):
    """Read only one local archive. Skip directories, remote sources and oversized documents."""
    global _warm
    if (os.getenv("SC2_ACCEL_PREFETCH")=="0" or os.getenv("SC2_ACCEL_INDEX")=="off"
            or not path.anchor or path.anchor.startswith("\\\\")):
        return None
    import ctypes as c
    import stat
    if c.windll.kernel32.GetDriveTypeW(c.c_wchar_p(path.anchor))!=3:
        return None
    info=path.stat()
    if not stat.S_ISREG(info.st_mode) or info.st_size>512*1024*1024:
        return None
    future=Future()
    with _lock:
        _warm=(path,locale,time.monotonic()+240,future)
    def read():
        try:
            start=time.perf_counter()
            from core import fingerprint
            stamp=_stamp(path)
            if not stamp:
                future.set_result((None,None))
                return
            digest=fingerprint(path,locale)
            if stamp!=_stamp(path):
                raise ValueError("Archive changed during read-ahead")
        except Exception as exc:
            future.set_result((None,None))
            log("archive-prime-skipped",reason=type(exc).__name__)
        else:
            future.set_result((stamp,digest))
            log("archive-primed",seconds=time.perf_counter()-start,bytes=stamp[2])
    thread=threading.Thread(target=read,name="map-read-ahead",daemon=True)
    try:
        thread.start()
    except RuntimeError:
        future.set_result((None,None))
    return future
