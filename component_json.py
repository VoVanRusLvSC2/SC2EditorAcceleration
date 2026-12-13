"""Reuse JSON written by the current Python encoder, only inside read-only builds."""
import zlib
import os

PREFIX=b'{"rows": ['
SUFFIX=b'], {}, [], []]'
MIN_BYTES=16*1024
MAX_BYTES=32*1024*1024


def row_bytes(parsed,payload):
    # Never splice bytes read from persistent storage. Only use the direct
    # output of serialize_index((rows,{},[],[])) in the default format.
    if (int(os.getenv("SC2_ACCEL_JSON_MIN_KIB",MIN_BYTES//1024))*1024<=len(payload)<=MAX_BYTES and parsed[0] and not any(parsed[1:]) and
            payload.startswith(b"[[[") and payload.endswith(SUFFIX)):
        return memoryview(payload)[2:-len(SUFFIX)]
    return None


class RowSlices:
    def __init__(self):
        self.fragments=[]
        self.size=0

    def add(self,offset,count,encoded):
        if encoded and count and self.size+len(encoded)<=MAX_BYTES:
            self.fragments.append((offset,offset+count,encoded))
            self.size+=len(encoded)

    def chunks(self,result,encode):
        outer=encode(dict(result,rows=[]))
        if not outer.startswith(PREFIX+b']'):
            raise ValueError("Unexpected JSON formatting")
        rows=result["rows"]
        index=0
        yield PREFIX
        for start,end,chunk in self.fragments:
            if index:
                yield b', '
            if index<start:
                yield memoryview(encode(rows[index:start]))[1:-1]
                yield b', '
            yield chunk
            index=end
        if index<len(rows):
            yield b', '
            yield memoryview(encode(rows[index:]))[1:-1]
        yield outer[len(PREFIX):]

    def compress(self,result,encode,mode):
        if self.fragments:
            try:
                parts=self.chunks(result,encode)
                if mode=="stream":
                    obj=zlib.compressobj(1)
                    length=0
                    output=[]
                    for part in parts:
                        length+=len(part)
                        output.append(obj.compress(part))
                    output.append(obj.flush())
                    return b"".join(output),length
                raw=b"".join(parts)
            except ValueError:
                raw=encode(result)
        else:
            raw=encode(result)
        return zlib.compress(raw,1),len(raw)
