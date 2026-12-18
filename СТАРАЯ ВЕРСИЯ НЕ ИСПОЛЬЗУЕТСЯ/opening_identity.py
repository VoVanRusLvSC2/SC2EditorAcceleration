"""One launch only. Overlap the Editor SHA-256 with the user's file choice."""
import hashlib
import msvcrt
import os
import threading
from contextlib import contextmanager
from pathlib import Path


@contextmanager
def locked_reader(path):
    import win32file as w
    try:
        handle = w.CreateFile(str(path), w.GENERIC_READ, w.FILE_SHARE_READ | w.FILE_SHARE_DELETE,
                          None, w.OPEN_EXISTING, 0, None)
    except w.error as exc:
        raise OSError(str(exc)) from exc
    try:
        fd = msvcrt.open_osfhandle(int(handle), os.O_RDONLY | os.O_BINARY)
        handle.Detach()  # the file descriptor now owns the Windows handle
    finally:
        if handle:
            handle.Close()
    with os.fdopen(fd, "rb") as stream:
        yield stream


class OpeningIdentity:
    def __init__(self, path, *, lifetime=15):
        self.path = Path(path)
        self.lifetime = lifetime
        self.done = threading.Event()
        self.cancel = threading.Event()
        self.lock = threading.Lock()
        self.result = None

    def _read(self):
        try:
            with locked_reader(self.path) as stream:
                if self.cancel.is_set():
                    return
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
                stamp = os.fstat(stream.fileno())
                with self.lock:
                    self.result = (stamp, digest)
                    self.done.set()
                self.cancel.wait(self.lifetime)
                with self.lock:
                    self.result = None
        except (OSError, ImportError, ValueError, RuntimeError):
            pass  # The normal synchronous identity check remains authoritative.
        finally:
            self.done.set()

    def __enter__(self):
        self.worker = threading.Thread(target=self._read, daemon=True)
        self.worker.start()
        return self

    def __exit__(self, *exc):
        self.cancel.set()

    def get(self, executable):
        if not self.done.wait(1):
            self.cancel.set()
            return None
        with self.lock:
            if self.cancel.is_set() or self.result is None:
                return None
            try:
                stamp, digest = self.result
                current = executable.stat()
                if (stamp.st_ino and os.path.samestat(stamp, current)
                        and stamp.st_size == current.st_size
                        and stamp.st_mtime_ns == current.st_mtime_ns):
                    return digest
            except OSError:
                pass
            finally:
                self.cancel.set()
        return None
