"""Obtain a read-only local NTFS file identity from one short-lived handle."""
import ctypes as c
from ctypes import wintypes as w


kernel=c.WinDLL("kernel32",use_last_error=True)
create=kernel.CreateFileW
create.argtypes=[w.LPCWSTR,w.DWORD,w.DWORD,c.c_void_p,w.DWORD,w.DWORD,w.HANDLE]
create.restype=w.HANDLE
close=kernel.CloseHandle
close.argtypes=[w.HANDLE]
close.restype=w.BOOL
details=kernel.GetFileInformationByHandleEx
details.argtypes=[w.HANDLE,c.c_int,c.c_void_p,w.DWORD]
details.restype=w.BOOL
volume=kernel.GetVolumeInformationByHandleW
volume.argtypes=[w.HANDLE,w.LPWSTR,w.DWORD,c.POINTER(w.DWORD),c.POINTER(w.DWORD),
                 c.POINTER(w.DWORD),w.LPWSTR,w.DWORD]
volume.restype=w.BOOL
drive=kernel.GetDriveTypeW
drive.argtypes=[w.LPCWSTR]
drive.restype=w.UINT

class Basic(c.Structure):
    _fields_=[("created",c.c_longlong),("access",c.c_longlong),("written",c.c_longlong),
              ("changed",c.c_longlong),("attributes",w.DWORD)]

class Standard(c.Structure):
    _fields_=[("allocation",c.c_longlong),("size",c.c_longlong),("links",w.DWORD),
              ("deleting",c.c_ubyte),("directory",c.c_ubyte)]

class FileId(c.Structure):
    _fields_=[("serial",c.c_ulonglong),("number",c.c_ubyte*16)]

def coarse_clock():
    # NTFS may assign the very same ChangeTime to consecutive writes within
    # one system tick. Only reuse digests read after that tick has passed.
    value=c.c_ulonglong()
    kernel.GetSystemTimeAsFileTime(c.byref(value))
    return value.value

def local(path):
    return bool(path.anchor and not path.anchor.startswith("\\\\") and path.is_absolute()
                and drive(path.anchor)==3)

def identity(path):
    if not local(path):
        return None
    # All sharing modes stay enabled, including rename. Skip reparse points.
    handle=create(str(path),0x80,7,None,3,0x00200000,None)
    if handle in (None,w.HANDLE(-1).value):
        return None
    try:
        basic=Basic()
        info=Standard()
        file_id=FileId()
        fs=c.create_unicode_buffer(32)
        if (not details(handle,0,c.byref(basic),c.sizeof(basic)) or
                basic.attributes & (0x10|0x400|0x1000) or
                min(basic.created,basic.written,basic.changed)<=0 or
                not details(handle,1,c.byref(info),c.sizeof(info)) or
                info.directory or info.deleting or info.size<0 or
                not details(handle,18,c.byref(file_id),c.sizeof(file_id)) or
                not file_id.serial or not any(file_id.number) or
                not volume(handle,None,0,None,None,None,fs,len(fs)) or fs.value!="NTFS"):
            return None
        return (file_id.serial,bytes(file_id.number),info.size,basic.written,basic.created,basic.changed)
    finally:
        close(handle)
