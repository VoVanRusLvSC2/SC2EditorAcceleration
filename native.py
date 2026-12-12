import ctypes as c
import os
import struct
from pathlib import Path
from PIL import Image
from workload import budget, worker_count

DLL = Path(__file__).parent / "bin/SC2EditorAccelerator.dll"
lib = c.CDLL(str(DLL))
Ptr = c.c_void_p
U = c.c_uint32
lib.SearchRows.argtypes = [c.POINTER(c.c_char_p), c.c_int, c.POINTER(c.c_char_p), c.c_int, Ptr, c.c_int]
lib.DecodeTerrain.argtypes = [Ptr, c.c_size_t, Ptr, U, U, c.c_int]
lib.CreateRenderer.argtypes = [c.c_int]
lib.CreateRenderer.restype = Ptr
lib.DestroyRenderer.argtypes = [Ptr]
lib.DrawTerrain.argtypes = [Ptr, Ptr, U, U, Ptr]
MAX_WORKERS = 16
WORKERS = max(1, min(MAX_WORKERS, int(os.getenv("SC2_ACCEL_THREADS", str(min(MAX_WORKERS, os.cpu_count() or 1))))))


# Minimums selected by the paired full-dispatch tests. The standalone
# harness can enable each candidate at other sizes without rewriting source.
NARROW=True
LONGEST=True
NARROW_MIN=20000
LONGEST_MIN=50000
_subset=getattr(lib,"SearchRowsSubset",None)
if _subset:
    _subset.argtypes=[Ptr,c.c_int,Ptr,c.c_int,Ptr,c.c_int,Ptr,Ptr,c.c_int]
    _subset.restype=c.c_int

# Keep one immutable UTF-8 pool alive while any group refers to its rows.
class SearchIndex:
    def __init__(self, rows):
        self.rows=(c.c_char_p * len(rows))(*(row.encode() for row in rows))
        self.indices=None
        self.length=len(rows)
        self._previous=None

    def subset(self,indices):
        from array import array
        positions=array("I",indices)
        if self.indices is not None or (positions and max(positions)>=len(self.rows)):
            raise ValueError("Invalid native index positions")
        group=object.__new__(SearchIndex)
        group.rows=self.rows
        group.indices=(U*len(positions)).from_buffer(positions)
        group.length=len(positions)
        group._previous=None
        return group

    def find(self, terms, workers=None, *, cancelled=None):
        if workers is None:
            workers=WORKERS if "SC2_ACCEL_THREADS" in os.environ else min(8,WORKERS)
        if not 1<=workers<=MAX_WORKERS:
            raise ValueError("Worker limit must be 1..16")
        terms=tuple(terms)
        previous=self._previous
        mask=None
        # The complete mask (not the displayed top 400) is for this exact group.
        if (NARROW and previous and terms and previous[0] != terms and len(terms)<=16 and
                not any("\0" in term for term in terms) and
                all(any(t in term for term in terms) for t in previous[0])):
            mask=previous[1]
        ordered=sorted(terms,key=len,reverse=True) if LONGEST and self.length>=LONGEST_MIN and len(terms)>1 else terms
        words=(c.c_char_p*len(terms))(*(term.encode() for term in ordered))
        hits=bytearray(self.length)
        if not self.length:
            return hits
        output=(c.c_ubyte*self.length).from_buffer(hits)
        team=worker_count(workers,self.length,512)
        with budget.slots(WORKERS,team,foreground=True,cancelled=cancelled) as granted:
            if not _subset:
                rows=self.rows if self.indices is None else (c.c_char_p*self.length)(
                    *(self.rows[i] for i in self.indices))
                ok=lib.SearchRows(rows,self.length,words,len(terms),output,granted)
            elif not cancelled or self.length<=65536:
                if self.indices is None and mask is None:
                    ok=lib.SearchRows(self.rows,self.length,words,len(terms),output,granted)
                else:
                    ok=_subset(self.rows,len(self.rows),self.indices,self.length,words,len(terms),
                               mask,output,granted)
            else:
                # Match the team size between adjacent chunks. Changing the
                # OpenMP team on every short tail can cost more than the search.
                step=65536
                mask_ptr=c.c_char_p(mask) if mask is not None else None
                for pos in range(0,self.length,step):
                    if cancelled and cancelled():
                        raise InterruptedError("Superseded search")
                    if self.indices is None:
                        pool=c.byref(self.rows,pos*c.sizeof(Ptr))
                        size,indices=self.length-pos,None
                    else:
                        pool,size=self.rows,len(self.rows)
                        indices=c.byref(self.indices,pos*c.sizeof(U))
                    ok=_subset(pool,size,indices,min(step,self.length-pos),words,len(terms),
                               c.cast(mask_ptr,Ptr).value+pos if mask_ptr else None,
                               c.byref(output,pos),granted)
                    if not ok:
                        break
            if not ok:
                raise ValueError("DLL отказалась выполнять поиск")
        if cancelled and cancelled():
            raise InterruptedError("Superseded search")
        if NARROW and terms and len(terms)<=16 and self.length>=NARROW_MIN and _subset and not any("\0" in t for t in terms):
            self._previous=(terms,bytes(hits))
        return hits


def terrain_image(data, software=False):
    if len(data) < 32 or data[:4] != b"HMAP":
        raise ValueError("Требуется HMAP")
    version, w, h = struct.unpack_from("<III", data, 4)
    if version != 101 or not (0 < w <= 8192 and 0 < h <= 8192) or 32 + 6*w*h != len(data):
        raise ValueError("Неизвестный формат HMAP")
    grid = (U * (w*h))()
    pixels = (U * (w*h))()
    with budget.slots(WORKERS,worker_count(WORKERS,w*h,8192)) as granted:
        if not lib.DecodeTerrain(data, len(data), grid, w, h, granted):
            raise ValueError("Ошибка чтения высот")
    budget.checkpoint()
    renderer = lib.CreateRenderer(software)
    if not renderer and not software:
        renderer = lib.CreateRenderer(True)
    if not renderer:
        raise ValueError("Устройство D3D11 недоступно")
    try:
        if not lib.DrawTerrain(renderer, grid, w, h, pixels):
            raise ValueError("Ошибка рендера D3D11")
        return Image.frombytes("RGBA", (w, h), bytes(pixels))
    finally:
        lib.DestroyRenderer(renderer)


def model_fields(blob):
    """Project id, localization key and model file using a per-call native reader."""
    fn=getattr(lib,"ProjectModelXml",None)
    if not fn or not blob or len(blob)>32*1024*1024 or os.getenv("SC2_ACCEL_MODEL_XML")=="0":
        return None
    fn.argtypes=[Ptr,U,Ptr,U]
    fn.restype=c.c_int
    capacity=min(1024*1024,max(128,len(blob)//4))
    for _ in range(2):
        output=c.create_unicode_buffer(capacity)
        used=fn(blob,len(blob),output,capacity)
        if used<0 or used>32*1024*1024:
            return None
        if used<=capacity:
            if not used:
                return []
            values=c.wstring_at(output,used).split("\0")
            if values.pop() or len(values)%3:
                return None
            return list(zip(values[::3],values[1::3],values[2::3]))
        capacity=used
    return None
