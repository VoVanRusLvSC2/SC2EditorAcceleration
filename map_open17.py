"""Open a second private archive with the native File/Open dialog, within the same process."""
import time
from pathlib import Path
import shutil
import picker_windows as ui
import modules as win
from data16 import cycles
from live16 import counts,responsive,verify_tree
from bench17 import digest


def measure_map(path,backend,pid,base,worker,record,folder):
    src=path.resolve(strict=True)
    if src.suffix.lower()!=".sc2map" or not src.is_file():raise ValueError("map fixture required")
    target=folder/"Second.SC2Map"
    if target.exists() or ui.pid_of(base)!=pid or not ui.caption(base).startswith("Triggers - "):
        raise ValueError("wrong worker or target")
    sha=digest(src)
    shutil.copyfile(src,target)
    if digest(target)!=sha:raise ValueError("bad copy")
    before=cycles(base)
    start=time.perf_counter()
    opened=worker("/open",dict(map=str(target),render_backend=backend))
    native=opened["nativeLoad"]
    document=Path(opened["openedCopy"])
    reply=time.perf_counter()-start
    if (opened["status"]!="HIDDEN_NATIVE_DOCUMENT_OPENED" or not opened["sourceUnchanged"]
        or native["pid"]!=pid or not native["mapLoaded"] or native["loadStage"]!=5
        or document.name.casefold() not in ui.caption(base).casefold() or ui.pid_of(base)!=pid
        or not responsive(base,ui.caption(base))):
        raise ValueError("native document activation unconfirmed")
    tree,=[h for h in ui.children(base) if ui.cls(h)=="SysTreeView32" and ui.control_id(h)==18 and win.visible(h)]
    selection=verify_tree(tree)
    controls=counts(base)
    if not responsive(base,ui.caption(base)):raise RuntimeError("no response after selection")
    elapsed=time.perf_counter()-start
    used=cycles(base)-before
    time.sleep(.2)
    if counts(base)!=controls or any(digest(p)!=sha for p in (src,target,document)):
        raise ValueError("document or controls changed")
    record("File/Open",elapsed,[sha,selection,controls],"active-map",reply=round(reply,5),cycles=used,
           command=native["loadCommandId"],document=src.name)
