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


class SearchIndex:
    def __init__(self, rows):
        self.rows = (c.c_char_p * len(rows))(*(row.encode() for row in rows))

    def find(self, terms, workers=None):
        if workers is None:
            # Search saturates earlier than terrain decoding on the measured catalog.
            workers = WORKERS if "SC2_ACCEL_THREADS" in os.environ else min(8, WORKERS)
        words = (c.c_char_p * len(terms))(*(term.encode() for term in terms))
        hits = bytearray(len(self.rows))
        output = (c.c_ubyte * len(hits)).from_buffer(hits)
        if not 1 <= workers <= MAX_WORKERS:
            raise ValueError("Worker limit must be 1..16")
        team = worker_count(workers,len(self.rows),512)
        with budget.slots(WORKERS,team,foreground=True) as granted:
            if not lib.SearchRows(self.rows, len(self.rows), words, len(words), output, granted):
                raise ValueError("DLL отказалась выполнять поиск")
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
