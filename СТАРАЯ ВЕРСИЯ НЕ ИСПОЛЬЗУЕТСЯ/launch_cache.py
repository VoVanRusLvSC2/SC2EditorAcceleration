"""Share a bounded number of local archive reads between indexers in this process."""
from collections import OrderedDict
from concurrent.futures import Future, TimeoutError, CancelledError
import os
import sys
import threading
import time

_lock=threading.Lock()
_warm=None
_CAPACITY=8
_MAX_BYTES=512*1024*1024
_TTL=240
_WAIT=2.0

def native_stamp(path):
    # The background prefetcher starts before native.py is normally loaded.
    # Do not import image or search libraries just to read a file stamp.
    impl=getattr(sys.modules.get("native"),"archive_stamp",None)
    if impl is None or os.getenv("SC2_ACCEL_NATIVE_STAMP")=="0":
        return False
    return impl(path)

def _stamp(path):
    try:
        value=native_stamp(path)
        if value is not False:
            return value
        from archive_identity import identity
        return identity(path)
    except (OSError,ValueError,RuntimeError,ImportError,AttributeError):
        return None

def _before_read(path,*,background=False,initial=None):
    stamp=initial if initial is not None else _stamp(path)
    if not stamp or len(stamp)!=6:
        return None
    from archive_identity import coarse_clock
    now=coarse_clock()
    if stamp[-1]<now:
        return stamp
    if not background or stamp[-1]>now:
        return None
    # Only the optional background prefetcher can wait for the next NTFS
    # tick. Ordinary index requests always fall back to a fresh read.
    deadline=time.monotonic()+.025
    while coarse_clock()==now and time.monotonic()<deadline:
        time.sleep(.001)
    if coarse_clock()>now and _stamp(path)==stamp:
        return stamp
    return None

def _key(path,locale):
    # The SHA prefix includes the exact spelling even on case-insensitive volumes.
    return str(path),locale

def _reserve(key,previous=None):
    global _warm
    now=time.monotonic()
    with _lock:
        if _warm is None:
            _warm=OrderedDict()
        current=_warm.get(key)
        if current and current[0]>now and current[1] is not previous:
            _warm.move_to_end(key)
            return current[1],False
        if current:
            del _warm[key]
        if len(_warm)>=_CAPACITY:
            # Never keep adding queued work when every slot is already occupied.
            victim=next((k for k,(deadline,f) in _warm.items() if f.done() or deadline<=now),None)
            if victim is None:
                return None,False
            del _warm[victim]
        future=Future()
        future.set_running_or_notify_cancel()
        _warm[key]=(now+_TTL,future)
        return future,True

def _publish(key,future,result):
    if not result[0]:
        with _lock:
            if _warm and key in _warm and _warm[key][1] is future:
                del _warm[key]
    future.set_result(result)

def _take(future,path,cancelled):
    limit=time.monotonic()+_WAIT
    while True:
        if cancelled and cancelled():
            raise InterruptedError("Superseded archive read")
        left=limit-time.monotonic()
        if left<=0:
            return None
        try:
            stamp,digest=future.result(timeout=min(.025,left) if cancelled else left)
            return digest if stamp and _stamp(path)==stamp else None
        except TimeoutError:
            continue
        except CancelledError:
            return None

def index_key(path,locale,*,cancelled=None,initial=None):
    from core import fingerprint
    if cancelled and cancelled():
        raise InterruptedError("Superseded archive read")
    if os.getenv("SC2_ACCEL_SHARE_ARCHIVES")=="0":
        return fingerprint(path,locale)
    key=_key(path,locale)
    previous=None
    for _ in range(2):
        future,owner=_reserve(key,previous)
        if future is None:
            break
        if not owner:
            value=_take(future,path,cancelled)
            if value is not None:
                return value
            if not future.done():
                break
            previous=future
            continue
        result=(None,None)
        try:
            stamp=_before_read(path,initial=initial if previous is None else None)
            if not stamp or stamp[2]>_MAX_BYTES:
                return fingerprint(path,locale)
            digest=fingerprint(path,locale)
            if cancelled and cancelled():
                raise InterruptedError("Superseded archive read")
            if stamp!=_stamp(path):
                raise ValueError("Archive changed during indexing")
            result=(stamp,digest)
            return digest
        finally:
            _publish(key,future,result)
    return fingerprint(path,locale)

def verify_saved(path,locale,expected):
    """Check that the document still matches the key after decoding a disk hit."""
    key=_key(path,locale)
    with _lock:
        item=_warm.get(key) if _warm else None
    if item and item[0]>time.monotonic() and item[1].done():
        if _take(item[1],path,None)==expected:
            return
    from core import fingerprint
    if fingerprint(path,locale)!=expected:
        raise ValueError("Source changed during saved index lookup")

def prime(path,locale="ruRU",*,log=lambda *a,**k:None):
    """Prefetch the local archive only. Never delay editor launch to join a reader."""
    if (os.getenv("SC2_ACCEL_PREFETCH")=="0" or os.getenv("SC2_ACCEL_INDEX")=="off"
            or os.getenv("SC2_ACCEL_SHARE_ARCHIVES")=="0" or not path.anchor
            or path.anchor.startswith("\\\\")):
        return None
    import stat
    from archive_identity import local
    if not local(path):
        return None
    info=path.stat()
    if not stat.S_ISREG(info.st_mode) or info.st_size>_MAX_BYTES:
        return None
    key=_key(path,locale)
    future,owner=_reserve(key)
    if not owner:
        if not future or not future.done() or _take(future,path,None) is not None:
            return future
        future,owner=_reserve(key,future)
        if not owner:
            return future
    def read():
        start=time.perf_counter()
        result=(None,None)
        try:
            from core import fingerprint
            stamp=_before_read(path,background=True)
            if not stamp:
                return
            log("file-read-begin",bytes=info.st_size)
            digest=fingerprint(path,locale)
            log("file-read-end",bytes=info.st_size)
            if stamp!=_stamp(path):
                raise ValueError("Archive changed during read-ahead")
            result=(stamp,digest)
        except Exception as exc:
            log("archive-prime-skipped",reason=type(exc).__name__)
        finally:
            _publish(key,future,result)
        if result[0]:
            log("archive-primed",seconds=time.perf_counter()-start,bytes=stamp[2])
    thread=threading.Thread(target=read,name="map-read-ahead",daemon=True)
    try:
        thread.start()
    except RuntimeError:
        _publish(key,future,(None,None))
    return future


# Publication checks are separate from speculative reads. A reader can share
# only a full SHA that is still in flight when it has finished its own work.
_verifying={}
_MIN_VERIFY=4*1024*1024

def verify_complete(path,locale,expected,cancelled=None):
    from core import fingerprint
    def check():
        if cancelled and cancelled():
            raise InterruptedError("Superseded archive verification")
    check()
    stamp=_before_read(path)
    if not stamp or not _MIN_VERIFY<=stamp[2]<=_MAX_BYTES:
        return fingerprint(path,locale)==expected
    identity=(_key(path,locale),expected,stamp)
    owner=False
    with _lock:
        pending=_verifying.get(identity)
        if pending is None and len(_verifying)<_CAPACITY:
            pending=Future()
            _verifying[identity]=pending
            owner=True
        joined=time.monotonic_ns()
    if pending is None:
        return fingerprint(path,locale)==expected
    if owner:
        result=None
        try:
            valid=fingerprint(path,locale)==expected
            finished=time.monotonic_ns()
            result=valid and _stamp(path)==stamp,finished
        finally:
            with _lock:
                _verifying.pop(identity,None)
            pending.set_result(result)
        check()
        return result[0]
    deadline=time.monotonic()+_WAIT
    while True:
        check()
        left=deadline-time.monotonic()
        if left<=0:break
        try:
            data=pending.result(timeout=min(.025,left) if cancelled else left)
        except TimeoutError:
            continue
        if data is not None and data[1]>=joined:
            check()
            return data[0] and _stamp(path)==stamp
        break
    # Another caller's timeout or read error is not proof of our revision.
    check()
    return fingerprint(path,locale)==expected
