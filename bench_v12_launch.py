"""Paired launch preparation. Never starts an Editor or opens a dialog."""
import json
import os
from pathlib import Path
import statistics
import subprocess
import sys
import time


def measure(path, fast, dialog):
    import editor_start
    import catalog_launch
    os.environ.update(SC2_V12_PIPELINE=fast, SC2_ACCEL_CATALOG="1")
    class Complete(Exception):
        pass
    def verify(cmd, pending=None):
        assert cmd[-1]=="-modcutscene"
        if catalog_launch.compatibility(Path(cmd[0]), pending)!="compatible":
            raise ValueError("Requires supported installation and built library")
        raise Complete
    editor_start.start_editor=verify
    sys.argv=["launch","--module","Cutscenes"]
    if dialog:
        from tkinter import filedialog
        import tkinter
        from unittest.mock import Mock
        tkinter.Tk=Mock
        def choose(**kwargs):
            nonlocal selected
            time.sleep(.65)
            selected=time.perf_counter()
            return path
        filedialog.askopenfilename=choose
    else:
        sys.argv.append(path)
    started=selected=time.perf_counter()
    try:
        editor_start.main()
    except Complete:
        end=time.perf_counter()
        print(json.dumps([round(1000*(end-selected),3),round(1000*(end-started),3)]))
    else:
        raise RuntimeError("No validation")


def pairs(path):
    clean={k:v for k,v in os.environ.items() if not k.startswith("SC2_") or k=="SC2_INSTALL"}
    result={}
    for mode in ("direct","dialog"):
        rows=[]
        for i in range(8):
            row={}
            for arm in "01"[::(-1)**i]:
                row[arm]=json.loads(subprocess.check_output(
                    [sys.executable,"-X","utf8",__file__,str(path),arm,mode],env=clean,timeout=12))
            rows.append(row)
        result[mode]=rows
        print(mode,[[statistics.median(r[k][j] for r in rows) for j in (0,1)] for k in "01"],
              sum(r["0"][0]>r["1"][0] for r in rows),flush=True)
    Path(".work/launch12.json").write_text(json.dumps(result,indent=2))


if __name__=="__main__":
    if len(sys.argv)==2:
        pairs(Path(sys.argv[1]).resolve(strict=True))
    else:
        measure(sys.argv[1],sys.argv[2],sys.argv[3]=="dialog")
