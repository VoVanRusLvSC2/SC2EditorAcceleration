"""Bounded read-ahead for a single local map. All content stays in the OS file cache."""
import os
import stat
import threading
import time
from pathlib import Path

from archive_identity import local

MIB = 1024 * 1024
LIMIT = 64 * MIB
# Skip cloud placeholders, reparse points, directories and offline content.
EXCLUDE = 0x400 | 0x1000 | 0x40000 | 0x400000


def regions(length):
    if length <= LIMIT:
        return [(0, length)]
    # MPQ tables may reside at the end of large archives.
    return [(0, LIMIT - 4 * MIB), (length - 4 * MIB, 4 * MIB)]


def read_ahead(path, stop, seconds=2.0):
    if path.suffix.casefold() not in (".sc2map", ".sc2mod") or not local(path):
        return 0
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_file_attributes & EXCLUDE:
        return 0
    deadline = time.monotonic() + seconds
    total = 0
    buf = memoryview(bytearray(min(info.st_size, MIB)))
    if not buf:
        return 0
    with path.open("rb", buffering=0) as stream:
        if not os.path.samestat(info, os.fstat(stream.fileno())):
            return 0
        for offset, length in regions(info.st_size):
            stream.seek(offset)
            while length:
                if stop.is_set() or time.monotonic() >= deadline:
                    return total
                count = stream.readinto(buf[:length])
                if not count:
                    return total
                total += count
                length -= count
    return total


def prepare(path, log):
    cancel = threading.Event()
    def job():
        try:
            begin = time.perf_counter()
            count = read_ahead(Path(path), cancel)
            log("map-read-ahead", bytes=count, elapsed=time.perf_counter()-begin)
        except (OSError, ValueError, MemoryError) as error:
            log("map-read-skipped", reason=type(error).__name__)
    threading.Thread(target=job, name="V12 map read", daemon=True).start()
    return cancel
