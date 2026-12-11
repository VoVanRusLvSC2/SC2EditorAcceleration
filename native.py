import ctypes as c
import os
import struct
from pathlib import Path
from PIL import Image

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
        if not lib.SearchRows(self.rows, len(self.rows), words, len(words), output, workers):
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
    if not lib.DecodeTerrain(data, len(data), grid, w, h, WORKERS):
        raise ValueError("Ошибка чтения высот")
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
