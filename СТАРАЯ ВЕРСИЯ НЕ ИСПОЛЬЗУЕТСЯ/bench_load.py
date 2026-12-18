"""Record CPU time of the game and competing editor processes without accessing their windows."""

import ctypes as c
from ctypes import wintypes as w
import pywintypes
import win32api
import win32process


def process_load(editor_pid):
    kernel = c.WinDLL("kernel32", use_last_error=True)
    name = kernel.QueryFullProcessImageNameW
    name.argtypes = [w.HANDLE, w.DWORD, w.LPWSTR, c.POINTER(w.DWORD)]
    data = {}
    for pid in win32process.EnumProcesses():
        if not pid or pid == editor_pid:
            continue
        try:
            handle = win32api.OpenProcess(0x1000, False, pid)
        except pywintypes.error:
            continue
        try:
            path = c.create_unicode_buffer(1024)
            count = w.DWORD(len(path))
            if not name(int(handle), 0, path, c.byref(count)):
                continue
            base = path.value.rsplit("\\", 1)[-1].lower()
            if base not in ("sc2.exe", "sc2_x64.exe", "sc2editor_x64.exe"):
                continue
            times = win32process.GetProcessTimes(handle)
            data[str(pid)] = {
                "image": base,
                "cpuSeconds": (times["KernelTime"] + times["UserTime"]) * 1e-7,
            }
        finally:
            handle.Close()
    return data
