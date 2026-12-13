"""Deterministic tests for XML parser differences on saved input, without any UI."""
import argparse
from collections import Counter
import os
import random
from unittest.mock import patch
import json
from bench_v10_profile import OUT, digest, utc, save
from test_xml_v10 import DATA, TRIGGER, native_rows
import core
import native

def cases():
    cases=[
        (DATA,'<Catalog>\r\n<СUnit id="Q" К="ы"><Name value="a&amp;&gt;"/>B&lt;текст</СUnit>\r\n</Catalog>'),
        (TRIGGER,'<TriggerData><Element Type="Trigger" Id="а"><Item Type="Trigger" Id="б"/></Element></TriggerData>'),
        (DATA,'<?xml version="1.0" encoding="utf-8"?><Catalog><X id="x"><!-- a --><![CDATA[x]]></X></Catalog>')]
    for index,(name,value) in enumerate(cases):
        blob=value.encode()
        for i in range(len(blob)+1):
            yield index,name,blob[:i]
            yield index,name,blob[:i]+blob[i+1:]
            for byte in (0,1,7,9,10,13,26,32,34,38,47,58,60,62,93,0x80,0xc0,0xff):
                yield index,name,blob[:i]+bytes([byte])+blob[i:]
        for char in range(256):
            for token in (f"&#{char};",f"&#x{char:x};",chr(char)):
                for spot in ([b'id="',b'B&lt;'] if name==DATA and not index else [b'Id="',b'id="']):
                    if spot in blob:
                        yield index,name,blob.replace(spot,spot+token.encode(),1)
        rng=random.Random(index)
        for _ in range(20000):
            i=rng.randrange(len(blob)+1)
            count=rng.randrange(4)
            s=blob[:i]+rng.randbytes(rng.randrange(1,5))+blob[i+count:]
            yield index,name,s

def main(dest):
    dest.mkdir(parents=True)
    stats=Counter()
    diffs=[]
    meta=dict(start=utc(),native=digest(native.DLL),code=digest("native.py"))
    with patch.dict(os.environ,SC2_ACCEL_SAVED_XML="off"):
        for i,(index,name,blob) in enumerate(cases()):
            try:
                expected,_,_,errors=core.parse_component(name,blob,"ruRU")
            except (LookupError,ValueError):
                errors=True
            got=native_rows(name,blob)
            if got is None:
                status="fallback-error" if errors else "fallback-ok"
            elif errors or got!=expected:
                status="mismatch"
                if len(diffs)<30:
                    diffs.append(dict(index=i,case=index,data=blob.hex(),rejected=bool(errors)))
            else:
                status="match"
            stats[index,status]+=1
    save(dest/"data.csv",[dict(case=k[0],status=k[1],count=v) for k,v in sorted(stats.items())])
    if diffs:
        save(dest/"mismatch.csv",diffs)
    meta.update(end=utc(),total=sum(stats.values()),different=sum(v for (i,s),v in stats.items() if s=="mismatch"))
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    print(meta["total"],meta["different"])
    assert not diffs
if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    main(OUT/p.parse_args().name)
