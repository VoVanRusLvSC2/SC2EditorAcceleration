"""Verify package hashes, versions and CPU entry points. No editor, hooks or device."""
import argparse
import ctypes as c
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
from bench_v10_profile import digest, utc
from check_launchers_v10 import version, BINARY

SC2="bin/SC2EditorAccelerator.dll"
CAT="bin/SC2EditorCatalog.dll"
API=("SearchRows SearchRowsSubset BindSearchPool BindSearchGroup SearchRowsPage "
     "RankSearchTerms RefineSearchRows RefineSearchPage LocalArchiveStamp "
     "EnumerateMapNames ProjectSavedXml").split()

def manifest(root):
    listing=root/"SHA256SUMS.txt"
    names=set()
    for line in listing.read_text("utf8").splitlines():
        checksum,name=line.split("  ",1)
        file=(root/name).resolve(strict=True)
        if not file.is_relative_to(root) or file in names or digest(file)!=checksum:
            raise ValueError(name)
        names.add(file)
    for required in (*BINARY.values(),SC2,CAT,"core.py","native.py","editor_start.py"):
        if (root/required).resolve() not in names:
            raise ValueError(required)
    return len(names)

def probe(root):
    # No hook registration. A zero-initialized, local CWPSTRUCT cannot target a window.
    class Packet(c.Structure):
        _fields_=[("lParam",c.c_ssize_t),("wParam",c.c_size_t),
                  ("message",c.c_uint),("hwnd",c.c_void_p)]
    cb=c.WinDLL(str(root/CAT)).EditorCatalogMessage
    cb.argtypes=[c.c_int,c.c_size_t,c.POINTER(Packet)]
    cb.restype=c.c_ssize_t
    msg=Packet()
    for _ in range(3):cb(0,0,c.byref(msg))

def compare(path):
    sys.path.insert(0,str(path))
    import native
    assert native.DLL.resolve()==path/SC2
    total=0
    for n in (1,399,401,4096,32769):
        s=[f"юнит {i:06} type-{i%29} models/file" for i in range(n)]
        base=native.SearchIndex(s)
        ids=[*range(n-1,-1,-2),0,0]
        for group,positions in ((base,range(n)),(base.subset(ids),ids)):
            for query in (["юнит"],["юнит","type-1"],["type-1","/file","00"],["file"],
                          ["type-2"],["type-20"],["не совпадает"]):
                expected=[i for i,j in enumerate(positions) if all(t in s[j] for t in query)]
                assert group.find(query,workers=2)==bytes(all(t in s[j] for t in query) for j in positions)
                if hasattr(group,"positions"):
                    assert group.positions(query,1201,workers=2)==expected[:1201]
                total+=1
    print(json.dumps({"queries":total,"native":digest(path/"native.py"),"dll":digest(path/SC2)}))

def run(root,old,folder):
    assert __debug__ and sys.maxsize>2**32
    folder.mkdir(parents=True)
    data=dict(start=utc(),verified=manifest(root),files={},symbols=API,rejected=[],pairs=[])
    for name in (*BINARY.values(),SC2,CAT):
        f=root/name
        assert version(f)=="10.0.0.0"
        data["files"][name]=dict(sha256=digest(f),version=version(f))
    library=c.CDLL(str(root/SC2))
    assert all(getattr(library,k) for k in API)
    tmp=root/".work"
    tmp.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=tmp) as path:
        scratch=Path(path).resolve()
        call=[sys.executable,"-B","-X","utf8",str(Path(__file__).resolve())]
        clean={k:v for k,v in os.environ.items() if not k.startswith(("SC2_ACCEL_","SC2_CATALOG_"))}
        for label,host in [("missing",None),("other",str(scratch/"other.exe")),("python",sys.executable)]:
            log=scratch/(label+".log")
            env=dict(clean,SC2_CATALOG_LOG=str(log))
            if host:env["SC2_ACCEL_CATALOG_HOST"]=host
            sp.run(call+["--probe",str(root)],env=env,timeout=30,check=True)
            lines=log.read_text("ascii").splitlines()
            assert len(lines)==1 and " host-rejected " in lines[0]
            data["rejected"].append(label)
        choices=[(root,root)]
        if old is not None:
            # V9 lacks a DLL version resource. Identify the published reference by digest.
            assert digest(old/SC2)=="6ddc9bf955168c32c5b6b6bf41a8d0d2c14f262be8f264f2a36de2a456f3fbe5"
            assert digest(old/"native.py")=="2bb5d90b77a978070cc31c1aebfa5d55ab996e12e17bc085aa713ed9050eef01"
            assert digest(old/"workload.py")=="d2de62e86b76ad3c6d3265badd5f1f65dca02f6abf2f7f64748d385e00009621"
            choices.extend([(old,root),(root,old)])
        for i,(bindings,binary) in enumerate(choices):
            dest=scratch/str(i)
            (dest/"bin").mkdir(parents=True)
            for name in ("workload.py","native.py"):
                shutil.copyfile(bindings/name,dest/name)
            shutil.copyfile(binary/SC2,dest/SC2)
            result=sp.check_output(call+["--compare",str(dest)],env=clean,timeout=90)
            proof=json.loads(result)
            assert proof["native"]==digest(bindings/"native.py") and proof["dll"]==digest(binary/SC2)
            data["pairs"].append(proof)
    data["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(data,indent=2),"utf8")
    print("Verified",data["verified"],"package files, 5 versions,",len(API),"exports,",
          len(data["rejected"]),"rejected hosts,",sum(p["queries"] for p in data["pairs"]),"query checks")

if __name__=="__main__":
    if not __debug__:raise SystemExit("Run without -O")
    if len(sys.argv)>1 and sys.argv[1]=="--probe":probe(Path(sys.argv[2]))
    elif len(sys.argv)>1 and sys.argv[1]=="--compare":compare(Path(sys.argv[2]))
    else:
        p=argparse.ArgumentParser()
        p.add_argument("result",type=Path)
        p.add_argument("--root",type=Path,default=Path(__file__).parent)
        p.add_argument("--v9",type=Path)
        a=p.parse_args()
        run(a.root.resolve(strict=True),a.v9.resolve(strict=True) if a.v9 else None,a.result)
