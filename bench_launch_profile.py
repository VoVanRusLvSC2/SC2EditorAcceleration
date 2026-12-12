"""Timestamp startup in an owned private Toolkit instance and test a bounded CPU boost."""
import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import threading
import time
from unittest.mock import patch

from catalog_launch import SUPPORTED
from counters import snapshot
from open_cpu import opening_cpu


def prepare(editor,source,folder,report,start,mode):
    session=folder/"sessions"
    done=threading.Event()
    changes=report["startupMarks"]={}
    schedule=report["startupPriority"]={}
    report["profile"]=mode
    def monitor():
        state=None
        with ExitStack() as stack:
            while not done.wait(.1):
                if state is None:
                    state=next(session.glob("run-*/workers/*/startup/state.json"),None)
                if state is None:
                    continue
                try:
                    data=json.loads(state.read_bytes())
                except (OSError,ValueError):
                    continue
                if not data.get("pid") or not data.get("createTimeFiletime"):
                    continue
                if not schedule:
                    p=snapshot(data["pid"])
                    if not p or p["created"]!=data["createTimeFiletime"] or data.get("editorSha256")!=SUPPORTED:
                        continue
                    stack.enter_context(opening_cpu(data["pid"],p["created"],mode=="boost",schedule))
                    report["startupPid"]=data["pid"]
                    changes["processObserved"]=time.perf_counter()-start
                for item in data.get("windows",()):
                    title=item.get("title","")
                    for tag,prefix in [("welcome","Welcome to "),("activity","Activity - "),
                                       ("window","Text - "),("document","Text - [")]:
                        if title.startswith(prefix):
                            changes.setdefault(tag,time.perf_counter()-start)
    with patch.dict(os.environ,SC2_ACCEL_WORKER_DIR=str(session)):
        t=threading.Thread(target=monitor,daemon=True)
        t.start()
        try:
            editor.prepare(source,"vulkan",report["initial"])
        finally:
            done.set()
            t.join()
        if (editor.receipt["pid"]!=report.get("startupPid") or not schedule
            or schedule.get("original")!=schedule.get("after")):
            raise RuntimeError("Could not verify startup identity or scheduling")
        print(mode,changes,schedule,flush=True)


if __name__=="__main__":
    from bench_window_response import measure,ROOT,toolkit
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture",choices=("DangerZone","DustlineJunction"))
    parser.add_argument("mode",choices=("base","boost","normal"))
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    sdk=ROOT/".work"/("sdk-v5" if args.mode=="base" else "sdk-launch-v7")
    if not (sdk/"bin-release/SC2NativeBridge.dll").is_file():
        parser.error("Expected prepared comparison SDK: "+str(sdk))
    toolkit.SDK=sdk
    measure(ROOT/".work/fixtures"/(args.fixture+".SC2Map"),True,args.output.resolve(),0,launch_profile=args.mode)
