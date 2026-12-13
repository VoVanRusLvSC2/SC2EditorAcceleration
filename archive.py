import ctypes as c
from contextlib import contextmanager
from project_paths import ROOT, dependency_path
from functools import lru_cache


@lru_cache(maxsize=1)
def library():
    path = dependency_path("SC2_STORMLIB", ROOT / "bin/StormLib.dll")
    lib = c.WinDLL(str(path), use_last_error=True)
    handle, word = c.c_void_p, c.c_uint32
    signatures = {
        "SFileOpenArchive": [c.c_wchar_p, word, word, c.POINTER(handle)],
        "SFileOpenFileEx": [handle, c.c_char_p, word, c.POINTER(handle)],
        "SFileGetFileSize": [handle, c.POINTER(word)],
        "SFileReadFile": [handle, handle, word, c.POINTER(word), handle],
        "SFileCloseFile": [handle], "SFileCloseArchive": [handle],
    }
    for name, args in signatures.items():
        getattr(lib, name).argtypes = args
        getattr(lib, name).restype = c.c_bool
    lib.SFileGetFileSize.restype = word
    return lib


@contextmanager
def opened(source):
    lib = library()
    archive = c.c_void_p()
    if not lib.SFileOpenArchive(str(source), 0, 0x100, c.byref(archive)):
        raise OSError(c.get_last_error(), str(source))
    try:
        yield archive
    finally:
        lib.SFileCloseArchive(archive)


def read_entry(source, entry):
    with opened(source) as handle:
        return read_open(handle, entry)


def read_open(archive, entry):
    lib = library()
    file = c.c_void_p()
    if not lib.SFileOpenFileEx(archive, entry.replace("/", "\\").encode(), 0, c.byref(file)):
        raise OSError(c.get_last_error(), entry)
    try:
        high, count = c.c_uint32(), c.c_uint32()
        size = lib.SFileGetFileSize(file, c.byref(high))
        if high.value or size > 128 * 1024 * 1024:
            raise ValueError(f"Слишком большой компонент: {entry}")
        data = c.create_string_buffer(size)
        if size and (not lib.SFileReadFile(file, data, size, c.byref(count), None) or count.value != size):
            raise OSError(c.get_last_error(), entry)
        return data.raw
    finally:
        lib.SFileCloseFile(file)
