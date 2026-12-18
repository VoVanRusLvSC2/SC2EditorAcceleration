import ctypes as c
import os
import struct
from pathlib import Path
from workload import budget, worker_count

DLL = Path(__file__).parent / "bin/SC2EditorAccelerator.dll"
lib = c.CDLL(str(DLL))
_archive_stamp=getattr(lib,"LocalArchiveStamp",None)
_stamp_array=c.c_uint64*7
if _archive_stamp is not None:
    _archive_stamp.argtypes=[c.c_wchar_p,c.POINTER(c.c_uint64),c.c_uint]
    _archive_stamp.restype=c.c_int

def archive_stamp(path):
    """One local read-only file handle. False requests the portable fallback."""
    if _archive_stamp is None:
        return False
    values=_stamp_array()
    status=_archive_stamp(str(path),values,7)
    if status<0:
        return None
    if status!=1:
        return False
    return (values[0],bytes(values)[8:24],values[3],values[4],values[5],values[6])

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

_bind_pool=getattr(lib,"BindSearchPool",None)
_bind_group=getattr(lib,"BindSearchGroup",None)
_page=getattr(lib,"SearchRowsPage",None)
if _bind_pool:
    _bind_pool.argtypes=[Ptr,c.c_size_t,Ptr,c.c_int]
    _bind_pool.restype=c.c_int
if _bind_group:
    _bind_group.argtypes=[Ptr,c.c_int,Ptr,c.c_int,Ptr]
    _bind_group.restype=c.c_int
if _page:
    _page.argtypes=[Ptr,c.c_int,Ptr,c.c_int,Ptr,c.c_int,Ptr,c.c_int,c.c_int,c.c_int]
    _page.restype=c.c_int

_rank=getattr(lib,"RankSearchTerms",None)
_refine=getattr(lib,"RefineSearchRows",None)
if _rank:
    _rank.argtypes=[Ptr,c.c_int,Ptr,c.c_int,Ptr,c.c_int,c.c_int]
    _rank.restype=c.c_int
if _refine:
    _refine.argtypes=[Ptr,c.c_int,Ptr,c.c_int,Ptr,c.c_int,Ptr,Ptr,c.c_int,c.c_int]
    _refine.restype=c.c_int

_refine_page=getattr(lib,"RefineSearchPage",None)
if _refine_page:
    _refine_page.argtypes=[Ptr,c.c_int,Ptr,c.c_int,Ptr,c.c_int,Ptr,c.c_int,Ptr]
    _refine_page.restype=c.c_int

PAGE_ACCUMULATE=os.getenv("SC2_ACCEL_PAGE_ACCUMULATE")!="0"
PAGE_PREFIX=8192 if os.getenv("SC2_ACCEL_PAGE_PREFIX")!="0" else 0
PAGE_BATCH=True
PAGE_REUSE=400
PAGE_STEADY=1536
PAGE_FIRST=32768
PAGE_REUSE_MIN=4096
RANK=8
RANK_MIN=16384
REFINE=3
DROP_OLD=True
PACKED=True
DIRECT_GROUP='initial'
BIND_CHECK=True
PAGE=True
PAGE_STEP=65536
PAGE_TEAM=0

def _pool(rows):
    if len(rows)>0x7fffffff:
        raise ValueError("Too many search rows")
    table=c.c_char_p*len(rows)
    if PACKED and _bind_pool and rows:
        try:
            blob=("\0".join(rows)+"\0").encode()
            view=table()
            if _bind_pool(blob,len(blob),view,len(rows)):
                view._blob=blob
                return view
        except MemoryError:
            pass
    return table(*(row.encode() for row in rows))

# Keep one immutable UTF-8 pool alive while any group refers to its rows.
class SearchIndex:
    def __init__(self, rows):
        self.rows=_pool(rows)
        self._view=None
        self.indices=None
        self.length=len(rows)
        self._previous=None
        self._recent=None
        self._prefix=None

    def subset(self,indices):
        from array import array
        positions=array("I",indices)
        fast_check=BIND_CHECK and DIRECT_GROUP=="initial" and _bind_group
        if (self.indices is not None or len(positions)>0x7fffffff or
                (positions and not fast_check and max(positions)>=len(self.rows))):
            raise ValueError("Invalid native index positions")
        group=object.__new__(SearchIndex)
        group.rows=self.rows
        group.indices=(U*len(positions)).from_buffer(positions)
        group.length=len(positions)
        group._previous=None
        group._recent=None
        group._prefix=None
        group._view=None
        if DIRECT_GROUP=="initial":
            group._buffers()
        return group

    def _buffers(self):
        if self.indices is not None and DIRECT_GROUP and _bind_group and self.length:
            view=self._view
            if view is None:
                view=(c.c_char_p*self.length)()
                if not _bind_group(self.rows,len(self.rows),self.indices,self.length,view):
                    raise ValueError("Invalid group position")
                view._owner=self.rows
                self._view=view
            return view,None
        return self.rows,self.indices

    def _words(self,terms,rows,indices):
        sample=RANK and _rank and self.length>=RANK_MIN and 1<len(terms)<=16
        if not sample and LONGEST and self.length>=LONGEST_MIN and len(terms)>1:
            terms=sorted(terms,key=len,reverse=True)
        words=(c.c_char_p*len(terms))(*(term.encode() for term in terms))
        if sample and not _rank(rows,len(rows),indices,self.length,words,len(terms),RANK):
            raise ValueError("Invalid search terms")
        return words

    def positions(self,terms,limit=400,workers=None,*,cancelled=None):
        """First matching local positions. Never cache a partial page as a mask."""
        if limit<=0:
            return []
        if not (PAGE and _page and _subset):
            mask=self.find(terms,workers,cancelled=cancelled)
            result=[]
            i=mask.find(1)
            while i>=0 and len(result)<limit:
                result.append(i)
                i=mask.find(1,i+1)
            return result
        if PAGE_BATCH:
            pages=self._pages(terms,workers,cancelled,limit)
            first=next(pages,[])
            if len(first)>=limit or (not PAGE_PREFIX and self.length<=PAGE_STEP and limit<=400):
                return first
            for batch in pages:
                first.extend(batch)
            return first
        return list(self.iter_positions(terms,workers,cancelled=cancelled,limit=limit))

    def iter_positions(self,terms,workers=None,*,cancelled=None,limit=None):
        """Yield further matches for clients that discard duplicates or empty fields."""
        if not (PAGE and _page and _subset):
            mask=self.find(terms,workers,cancelled=cancelled)
            pos=mask.find(1)
            while pos>=0 and (limit is None or limit>0):
                yield pos
                if limit is not None:
                    limit-=1
                pos=mask.find(1,pos+1)
            return
        for batch in self._pages(terms,workers,cancelled,limit):
            yield from batch

    def _pages(self,terms,workers,cancelled,limit):
        if workers is None:
            workers=WORKERS if "SC2_ACCEL_THREADS" in os.environ else min(8,WORKERS)
        if not 1<=workers<=MAX_WORKERS:
            raise ValueError("Worker limit must be 1..16")
        terms=tuple(terms)
        target=(U*400)()
        rows,indices=self._buffers()
        rememberable=(self.length>=min(PAGE_REUSE_MIN,PAGE_PREFIX or PAGE_REUSE_MIN)
                      and _refine_page and 0<len(terms)<=16 and not any("\0" in t for t in terms))
        keep=(PAGE_REUSE and self.length>=PAGE_REUSE_MIN and rememberable
              and (self.length<=PAGE_STEP or PAGE_ACCUMULATE))
        old=self._recent
        if keep and old and all(any(t in term for term in terms) for t in old[0]):
            changed=tuple(term for term in terms if term not in old[0])
            words=(c.c_char_p*len(changed))(*(term.encode() for term in changed))
            with budget.slots(WORKERS,1,foreground=True,cancelled=cancelled):
                count=_refine_page(rows,len(rows),indices,self.length,words,len(changed),old[1],old[2],target)
            if count<0 or count>old[2]:
                raise ValueError("Invalid native refinement")
            if cancelled and cancelled():
                raise InterruptedError("Superseded search")
            self._recent=(terms,target,count)
            yield target[:count if limit is None else min(count,limit)]
            return
        pos=0
        prefix_ok=PAGE_PREFIX and self.length>=PAGE_PREFIX and rememberable
        gathered=None
        prior=self._prefix if prefix_ok else None
        if prior and all(any(t in term for term in terms) for t in prior[0]):
            changed=tuple(term for term in terms if term not in prior[0])
            words=(c.c_char_p*len(changed))(*(term.encode() for term in changed))
            with budget.slots(WORKERS,1,foreground=True,cancelled=cancelled):
                count=_refine_page(rows,len(rows),indices,self.length,words,len(changed),prior[1],prior[2],target)
            if count<0 or count>prior[2]:
                raise ValueError("Invalid native prefix")
            if cancelled and cancelled():
                raise InterruptedError("Superseded search")
            # This table covers ONLY [0, pos). The tail has not been searched.
            pos=prior[3]
            self._prefix=(terms,target,count,pos)
            yield target[:count if limit is None else min(count,limit)]
            if limit is not None:
                limit-=count
                if limit<=0:
                    return
            if pos>=self.length:
                return
            if keep and PAGE_ACCUMULATE and count<400:
                gathered=target[:count]
            target=(U*400)()
        words=self._words(terms,rows,indices)
        cap=min(workers,PAGE_TEAM or workers)
        step=PAGE_STEP
        if PAGE_FIRST and self.length>PAGE_STEP:
            step=min(PAGE_FIRST,16384 if cap<=2 else PAGE_STEP)
        while pos<self.length and (limit is None or limit>0):
            end=min(self.length,pos+step)
            team=(cap if end-pos>=PAGE_STEADY else 1) if PAGE_STEADY else worker_count(cap,end-pos,512)
            amount=400 if limit is None else min(400,limit)
            with budget.slots(WORKERS,team,foreground=True,cancelled=cancelled,
                              long_scan=pos>=32768 and self.length>=131072) as granted:
                count=_page(rows,len(rows),indices,end,words,len(terms),target,amount,pos,granted)
            if count<0 or count>amount:
                raise ValueError("Invalid native search page")
            if cancelled and cancelled():
                raise InterruptedError("Superseded search")
            resume=end if count<amount else target[count-1]+1
            if keep and pos==0 and end==self.length and count<amount and count<=PAGE_REUSE:
                self._recent=(terms,target,count)
            elif keep and PAGE_ACCUMULATE and pos==0 and count<amount:
                gathered=target[:count]
            elif gathered is not None:
                if count+len(gathered)>min(PAGE_REUSE,400) or count==amount:
                    gathered=None
                elif resume==self.length:
                    if not gathered:
                        self._recent=(terms,target,count)
                    else:
                        gathered.extend(target[:count])
                        self._recent=(terms,(U*400)(*gathered),len(gathered))
                elif count:
                    gathered.extend(target[:count])
            remember=prefix_ok and not pos and count==amount and resume>=PAGE_PREFIX
            if remember:
                self._prefix=(terms,target,count,resume)
            yield target[:count]
            if limit is not None:
                limit-=count
            if remember and resume<self.length and (limit is None or limit>0):
                target=(U*400)()
            pos=resume
            if PAGE_FIRST and step<PAGE_STEP:
                step=min(PAGE_STEP,step*2)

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
        if not _subset:
            mask=None
        selected=terms
        if DROP_OLD and mask is not None:
            selected=tuple(term for term in terms if term not in previous[0])
        hits=bytearray(self.length)
        if not self.length:
            return hits
        output=(c.c_ubyte*self.length).from_buffer(hits)
        search_rows,indices=self._buffers()
        words=self._words(selected,search_rows,indices)
        refine=REFINE and _refine and mask is not None
        team=worker_count(workers,self.length,512)
        with budget.slots(WORKERS,team,foreground=True,cancelled=cancelled) as granted:
            if not _subset:
                rows=self.rows if self.indices is None else (c.c_char_p*self.length)(
                    *(self.rows[i] for i in self.indices))
                ok=lib.SearchRows(rows,self.length,words,len(words),output,granted)
            elif not cancelled or self.length<=65536:
                if refine:
                    ok=_refine(search_rows,len(search_rows),indices,self.length,words,len(words),
                               mask,output,REFINE,granted)
                elif indices is None and mask is None:
                    ok=lib.SearchRows(search_rows,self.length,words,len(words),output,granted)
                else:
                    ok=_subset(search_rows,len(search_rows),indices,self.length,words,len(words),
                               mask,output,granted)
            else:
                # Match the team size between adjacent chunks. Changing the
                # OpenMP team on every short tail can cost more than the search.
                step=65536
                mask_ptr=c.c_char_p(mask) if mask is not None else None
                for pos in range(0,self.length,step):
                    if cancelled and cancelled():
                        raise InterruptedError("Superseded search")
                    if indices is None:
                        pool=c.byref(search_rows,pos*c.sizeof(Ptr))
                        size,part=self.length-pos,None
                    else:
                        pool,size=search_rows,len(search_rows)
                        part=c.byref(indices,pos*c.sizeof(U))
                    old=c.cast(mask_ptr,Ptr).value+pos if mask_ptr else None
                    if refine:
                        ok=_refine(pool,size,part,min(step,self.length-pos),words,len(words),
                                   old,c.byref(output,pos),REFINE,granted)
                    else:
                        ok=_subset(pool,size,part,min(step,self.length-pos),words,len(words),
                                   old,c.byref(output,pos),granted)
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
    from PIL import Image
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

_saved_xml=getattr(lib,"ProjectSavedXml",None)
if _saved_xml:
    _saved_xml.argtypes=[Ptr,U,c.c_int,Ptr,U]
    _saved_xml.restype=c.c_int

def saved_records(blob,name,category,domain=""):
    """Read an entire supported component. None requires the ordinary parser."""
    if (not _saved_xml or not isinstance(blob,bytes) or not blob or len(blob)>32*1024*1024 or
            category not in ("trigger","catalog","layout")):
        return None
    import re
    prefix=blob[:512].removeprefix(b"\xef\xbb\xbf")
    if prefix.startswith(b"<?xml"):
        declaration,sep,_=prefix.partition(b"?>")
        if not sep or not re.fullmatch(
                rb"""<\?xml\s+version\s*=\s*(['"])1\.0\1(?:\s+encoding\s*=\s*(['"])(?i:utf-8)\2)?(?:\s+standalone\s*=\s*(['"])(?:yes|no)\3)?\s*""",
                declaration):
            return None
    triggers=category=="trigger"
    layout=category=="layout"
    if layout:
        from pathlib import PurePosixPath
        document=PurePosixPath(name.replace("\\","/")).stem
    mode=os.getenv("SC2_ACCEL_XML_BUFFER","sample")
    if mode=="sample" and len(blob)>=384*1024:
        length=len(blob)
        capacity=length*2
        if triggers:
            # Long chains of private calls usually emit very few owner records.
            sample=blob[:8192]
            visible=sum(sample.count(key) for key in (b'"Trigger"',b'"Variable"',b'"FunctionDef"',
                        b'"ParamDef"',b'"Preset"',b'"PresetValue"',b'"Structure"'))
            capacity=length if visible*640>=len(sample) else length//2
        elif layout and re.search(rb"(?:</[^<>\s]+>\s*){6}",blob[:8192]):
            # A long run of closing tags suggests repeated parent paths.
            capacity=length*5
        capacity=min(32*1024*1024,max(1024,capacity))
    elif mode in ("wide","mapped"):
        capacity=min(32*1024*1024,max(1024,len(blob)*(1 if triggers else 5 if layout else 2)))
    else:
        capacity=min(8*1024*1024,max(1024,len(blob)//2 if triggers else len(blob)*2))
    for _ in range(2):
        mapping=None
        if mode=="mapped" and capacity>=49152:
            import mmap
            try:
                mapping=mmap.mmap(-1,capacity*c.sizeof(c.c_wchar))
            except (OSError,ValueError,MemoryError):
                return None
            output=c.addressof(c.c_wchar.from_buffer(mapping))
        else:
            output=c.create_unicode_buffer(capacity)
        try:
            used=_saved_xml(blob,len(blob),1 if triggers else 3 if layout else 2,output,capacity)
            if used<0 or used>64*1024*1024:
                return None
            if used>capacity:
                capacity=used
                continue
            if not used:
                return []
            text=c.wstring_at(output,used)
        finally:
            del output
            if mapping is not None:
                mapping.close()
        values=text.split("\0")
        del text
        if values.pop() or len(values)%7:
            return None
        rows=[None]*(len(values)//7) if layout else []
        for i in range(0,len(values),7):
            ident,kind,label,asset,xml,fields,extra=values[i:i+7]
            if not ident or not kind or not xml:
                return None
            attributes=sorted(set(fields.split("\1"))) if fields else []
            if layout:
                if not asset.isdecimal() or len(asset)>10:
                    return None
                position=int(asset)
                if position>=len(rows) or rows[position] is not None:
                    return None
                rows[position]=["UI",document+ident,kind,name,label,"",xml,attributes,extra]
            else:
                names=extra.split("\1") if extra else []
                rows.append([kind if triggers else domain,ident,kind,name,label,asset,xml,
                             attributes,names if triggers else sorted(set(names))])
        return rows
    return None
