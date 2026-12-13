"""Read the neutral file names of an MPQ without starting an inspection helper.

This optimization is optional. Unknown ABI, unsafe paths, incomplete enumeration,
oversized or ambiguous data always return to the existing inspector.
"""
import ctypes as c
from functools import lru_cache
import re
from archive import library

U=c.c_uint32
H=c.c_void_p
_HEADER=5
_COUNT=36
_READ_CRC=0x100100

class Record(c.Structure):
    _fields_=[("name",c.c_char*260),("leaf",H),("index",U),("block",U),("size",U),
              ("flags",U),("packed",U),("low",U),("high",U),("locale",U)]

@lru_cache(maxsize=1)
def _api():
    lib=library()
    lib.SFileFindFirstFile.argtypes=[H,c.c_char_p,c.POINTER(Record),c.c_wchar_p]
    lib.SFileFindFirstFile.restype=H
    lib.SFileFindNextFile.argtypes=[H,c.POINTER(Record)]
    lib.SFileFindNextFile.restype=c.c_bool
    lib.SFileFindClose.argtypes=[H]
    lib.SFileFindClose.restype=c.c_bool
    lib.SFileGetFileInfo.argtypes=[H,U,H,U,c.POINTER(U)]
    lib.SFileGetFileInfo.restype=c.c_bool
    return lib

_UNSAFE=re.compile(r'[\x00-\x1f\x7f:*?"<>|]')
_RESERVED={b"CON",b"PRN",b"AUX",b"NUL"} | {
    (device+str(n)).encode() for device in ("COM","LPT") for n in range(1,10)}
_INTERNAL={b"(listfile)",b"(attributes)",b"(signature)"}

def _validate(raw,locale):
    if not raw or len(raw)>=259 or raw.startswith(b"File") and raw[12:13]==b".":
        raise ValueError("Unnamed or ambiguous MPQ entry")
    value=raw.replace(b"\\",b"/")
    name=value.decode("utf8")
    if _UNSAFE.search(name) or ".sc2mcp-" in name or ".sc2uimcp." in name:
        raise ValueError("Reserved MPQ file name")
    for part in value.split(b"/"):
        if not part or part.endswith((b".",b" ")) or part.split(b".",1)[0].upper() in _RESERVED:
            raise ValueError("Invalid MPQ path")
    return (locale,value.lower()),name

def enumerate_open(handle):
    lib=_api()
    offset=c.c_uint64()
    count=U()
    if (not lib.SFileGetFileInfo(handle,_HEADER,c.byref(offset),8,None) or
            not lib.SFileGetFileInfo(handle,_COUNT,c.byref(count),4,None) or
            not 0<count.value<=100000):
        raise ValueError("Missing MPQ identity or invalid count")
    result=[]
    seen=set()
    total=0
    data=Record()
    find=lib.SFileFindFirstFile(handle,b"*",c.byref(data),None)
    if not find or find==H(-1).value:
        raise OSError("MPQ enumeration failed")
    try:
        while True:
            key,name=_validate(data.name,data.locale)
            total+=data.size
            if (key in seen or len(seen)>=count.value or data.size>512*1024*1024 or total>2**32):
                raise ValueError("Duplicate or oversized MPQ entry")
            seen.add(key)
            if not data.locale and data.name not in _INTERNAL:
                result.append(name)
            c.set_last_error(0)
            if not lib.SFileFindNextFile(find,c.byref(data)):
                if c.get_last_error() not in (0,18):
                    raise OSError("MPQ enumeration interrupted")
                break
    finally:
        lib.SFileFindClose(find)
    if len(seen)!=count.value:
        raise ValueError("Incomplete MPQ enumeration")
    return result

def _native(handle,fn):
    fn.argtypes=[H,H,H,U,c.POINTER(U)]
    fn.restype=c.c_int
    required=U()
    capacity=65536
    for _ in range(2):
        data=c.create_string_buffer(capacity)
        status=fn(library()._handle,handle,data,capacity,c.byref(required))
        if status==1 and required.value<=capacity:
            if not required.value:
                return []
            result=data[:required.value]
            if result[-1]!=0:
                break
            return result[:-1].decode("utf8").split("\0")
        if status!=-1 or not capacity<required.value<=26000000:
            break
        capacity=required.value
    raise ValueError("Invalid native enumeration")

def names(path,native=None):
    if c.sizeof(H)!=8 or c.sizeof(Record)!=304:
        raise ValueError("Unsupported archive ABI")
    lib=_api()
    handle=H()
    if not lib.SFileOpenArchive(str(path),0,_READ_CRC,c.byref(handle)):
        raise OSError("MPQ open failed")
    try:
        return enumerate_open(handle) if native is None else _native(handle,native)
    finally:
        lib.SFileCloseArchive(handle)
