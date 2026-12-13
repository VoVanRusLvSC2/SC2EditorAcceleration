"""Bounded in-process snapshots of already parsed catalog components."""
from collections import OrderedDict
from threading import Lock
from sys import getsizeof

def size(snapshot):
    rows,labels,deps,warnings=snapshot
    total=256+getsizeof(rows)+getsizeof(labels)+getsizeof(deps)+getsizeof(warnings)
    for k,v in labels.items():
        total+=getsizeof(k)+getsizeof(v)
    for s in deps+warnings:
        total+=getsizeof(s)
    for row in rows:
        # Count repeated references separately. This conservatively charges
        # shared Python strings and does not rely on serialization ratios.
        total+=getsizeof(row)+sum(map(getsizeof,row))+sum(map(getsizeof,row[7]))
        if len(row)>8 and isinstance(row[8],tuple):
            total+=sum(map(getsizeof,row[8]))
    return total

def freeze(parsed):
    rows,labels,deps,warnings=parsed
    # Values from the standard XML projection are strings. Capture both
    # nested sequences. UI's ordinal string must not become a list of digits.
    output=[]
    for row in rows:
        if len(row) not in (8,9) or not isinstance(row[7],(list,tuple)):
            return None
        values=tuple(row[7])
        suffix=()
        if len(row)==9:
            part=row[8]
            if isinstance(part,(tuple,list)):
                part=tuple(part)
            elif not isinstance(part,str):
                return None
            suffix=(part,)
        output.append((*row[:7],values,*suffix))
    return tuple(output),dict(labels),tuple(deps),tuple(warnings)

def mutable_row(row):
    result=list(row)
    result[7]=list(row[7])
    if len(row)==9 and isinstance(row[8],tuple):
        result[8]=list(row[8])
    return result

class FrozenComponents:
    def __init__(self,limit=64*1024*1024,count=256):
        self.items=OrderedDict()
        self.lock=Lock()
        self.limit=limit
        self.count=count
        self.size=0
    def put(self,key,data):
        snapshot=freeze(data)
        if snapshot is None:return False
        charge=size(snapshot)
        if charge>self.limit:return False
        with self.lock:
            old=self.items.pop(key,None)
            if old:self.size-=old[0]
            self.items[key]=(charge,snapshot)
            self.size+=charge
            while self.size>self.limit or len(self.items)>self.count:
                self.size-=self.items.popitem(last=False)[1][0]
        return True
    def get(self,key,readonly=False):
        with self.lock:
            item=self.items.get(key)
            if item is None:return None
            self.items.move_to_end(key)
        rows,labels,deps,warnings=item[1]
        if readonly:return rows,labels.copy(),deps,warnings
        return [mutable_row(row) for row in rows],labels.copy(),list(deps),list(warnings)


class LibraryComponents:
    """Private results of the XML reader, only for the read-only Library path.

    No raw component or list survives into publicly editable records. Public
    build() calls use the separately serialized component cache.
    """
    def __init__(self,limit=192*1024*1024,count=256,text_limit=32*1024*1024):
        self.text_limit=text_limit
        self.text_size=0
        self.items=OrderedDict()
        self.lock=Lock()
        self.limit=limit
        self.count=count
        self.size=0

    def put(self,key,data,length,encoded=None):
        rows,labels,deps,warnings=data
        # The persisted UTF-8 length bounds the string payload. Charge up to
        # four bytes per character, list slots and object overhead separately.
        fields=sum(len(r[7])+(len(r[8]) if len(r)>8 and isinstance(r[8],list) else 0)
                   for r in rows)
        charge=(1024+4*length+1280*len(rows)+128*fields+
                384*len(labels)+160*(len(deps)+len(warnings)))
        if charge>self.limit:return False
        with self.lock:
            old=self.items.pop(key,None)
            if old:
                self.size-=old[0]
                self.text_size-=old[3]
            cost=0 if encoded is None else len(encoded.obj)
            if cost+self.text_size>self.text_limit:
                cost,encoded=0,None
            self.items[key]=(charge,data,encoded,cost)
            self.size+=charge
            self.text_size+=cost
            while self.size>self.limit or len(self.items)>self.count:
                discarded=self.items.popitem(last=False)[1]
                self.size-=discarded[0]
                self.text_size-=discarded[3]
        return True

    def get(self,key,with_json=False):
        with self.lock:
            value=self.items.get(key)
            if value is None:return None
            self.items.move_to_end(key)
            return (*value[1],value[2]) if with_json else value[1]
