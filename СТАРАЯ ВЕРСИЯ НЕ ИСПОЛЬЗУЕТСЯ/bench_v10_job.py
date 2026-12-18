"""Count CPU of the benchmark worker and all spawned parsers, even after exit.

Windows x64 only. No limits, flags, priority or other job policies are set.
"""
import ctypes as C
from ctypes.wintypes import HANDLE, DWORD, BOOL

class Basic(C.Structure):
    _fields_ = [(k,C.c_int64) for k in ("user","kernel","periodUser","periodKernel")] + [
        (k,DWORD) for k in ("faults","processes","active","terminated")]

class Extended(C.Structure):
    _fields_ = [("processUser",C.c_int64),("jobUser",C.c_int64),("flags",DWORD),
                ("minWS",C.c_size_t),("maxWS",C.c_size_t),("count",DWORD),
                ("affinity",C.c_size_t),("priority",DWORD),("schedule",DWORD),
                ("io",C.c_uint64*6),("processLimit",C.c_size_t),("jobLimit",C.c_size_t),
                ("processPeak",C.c_size_t),("totalPeak",C.c_size_t)]


class CpuFamily:
    def __init__(self):
        assert C.sizeof(Basic)==48 and C.sizeof(Extended)==144
        k=self.k=C.WinDLL("kernel32",use_last_error=True)
        k.CreateJobObjectW.argtypes=[C.c_void_p,C.c_wchar_p]
        k.CreateJobObjectW.restype=HANDLE
        k.AssignProcessToJobObject.argtypes=[HANDLE,HANDLE]
        k.AssignProcessToJobObject.restype=BOOL
        k.QueryInformationJobObject.argtypes=[HANDLE,DWORD,C.c_void_p,DWORD,C.c_void_p]
        k.QueryInformationJobObject.restype=BOOL
        k.CloseHandle.argtypes=[HANDLE]
        self.h=k.CreateJobObjectW(None,None)
        if not self.h:
            raise C.WinError(C.get_last_error())
        if not k.AssignProcessToJobObject(self.h,HANDLE(-1)):
            error=C.get_last_error()
            self.close()
            raise C.WinError(error)

    def close(self):
        if self.h:
            self.k.CloseHandle(self.h)
            self.h=None

    def snapshot(self):
        info,mem=Basic(),Extended()
        for kind,sample in ((1,info),(9,mem)):
            if not self.k.QueryInformationJobObject(self.h,kind,C.byref(sample),C.sizeof(sample),None):
                raise C.WinError(C.get_last_error())
        return (info.user+info.kernel)/10000,info.processes,mem.totalPeak,info.active
