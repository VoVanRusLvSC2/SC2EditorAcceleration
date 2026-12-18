"""Bounded local decompilation on a private 9.3 database copy. No changes to sources."""
import hashlib,json,shutil,struct,subprocess,sys
from pathlib import Path
from catalog_launch import GAME,SUPPORTED
from acceleration17 import HOME

database=Path("L:/SC2_Research_20261214/UnwindRuns/98745/Chains98745.i64")
def run(name,targets):
    assert name.isalnum() and len(targets)<=160
    d=HOME/"ida"/name
    data=(GAME/"Support64/SC2Editor_x64.exe").read_bytes()
    assert hashlib.sha256(data).hexdigest()==SUPPORTED
    pe,=struct.unpack_from("<I",data,60)
    rv,n=struct.unpack_from("<II",data,pe+24+112+24)
    section=pe+24+struct.unpack_from("<H",data,pe+20)[0]
    offset,=[o+rv-r for i in range(struct.unpack_from("<H",data,pe+6)[0])
             for _,r,size,o in [struct.unpack_from("<4I",data,section+i*40+8)] if r<=rv and rv+n<=r+size]
    entries={r:e for r,e,_ in struct.iter_unpack("<III",data[offset:offset+n])}
    ranges=[(r,entries[r]) for r in sorted(set(targets))]
    d.mkdir(exist_ok=False,parents=True)
    (d/"targets.json").write_text(json.dumps(ranges))
    shutil.copyfile(database,d/"copy.i64")
    shutil.copyfile(Path(__file__).with_name("ida_hot17.py"),d/"ida_hot17.py")
    subprocess.run(["E:/DevTools/IDA Professional 9.3/idat.exe","-A","-a","-Lbatch.log",
                    "-Sida_hot17.py "+str(d),"copy.i64"],cwd=d,check=True,creationflags=subprocess.CREATE_NO_WINDOW)
    items=[json.loads(line) for line in (d/"results.jsonl").read_text(encoding="utf8").splitlines()]
    print(len(items),"attempts",sum("code" in item for item in items),"exact")
if __name__=="__main__":run(sys.argv[1],[int(x,16) for x in sys.argv[2:]])
