"""Verify the deployed FirstOpen controller only against an owned child."""
import argparse
import json
import os
import threading
import time
from unittest.mock import patch
import win32process as wp
from bench_v10_profile import save,digest,utc,OUT
from bench_v10_priority import Owned,NORMAL,ABOVE
from open_cpu import opening_cpu
import opening_burst as burst

def verify(dest,iterations):
    dest.mkdir(parents=True)
    records=[]
    meta=dict(start=utc(),iterations=iterations,code={f:digest(f) for f in
        ("opening_burst.py","open_cpu.py","check_priority_v10.py")})
    with Owned() as worker:
        pid=worker.p.pid
        handle=int(worker.p._handle)
        created=worker.created
        for iteration in range(iterations):
            for case in ("ready","cancel","timeout","error","warm","overlap","disabled",
                         "pid_mismatch","external","below_normal","already_boosted"):
                initial={"below_normal":wp.BELOW_NORMAL_PRIORITY_CLASS,"already_boosted":ABOVE}.get(case,NORMAL)
                wp.SetPriorityClass(handle,initial)
                assert worker.priority()==initial
                started=threading.Event()
                finished=threading.Event()
                second=threading.Event()
                visits=[]
                def record(event,**fields):
                    if event=="first-open-priority":
                        visits.append(fields["module"])
                        (started if len(visits)==1 else second).set()
                    if event=="first-open-priority-end":finished.set()
                before=time.perf_counter()
                during=initial
                try:
                    with patch.object(burst,"record",record):
                        if case=="pid_mismatch":
                            try:
                                with opening_cpu(pid,created+1,True,{}):
                                    raise AssertionError("Mismatched process accepted")
                            except RuntimeError as err:
                                assert "PID" in str(err)
                        elif case=="disabled":
                            with patch.dict(os.environ,SC2_ACCEL_BOOST_OPEN="0"):
                                with burst.temporary_priority(pid,"Text") as controller:
                                    assert controller is None
                        elif case=="error":
                            try:
                                with patch.dict(os.environ,SC2_ACCEL_BOOST_OPEN="1"):
                                    with burst.temporary_priority(pid,"Text") as controller:
                                        assert started.wait(3)
                                        during=worker.priority()
                                        raise ValueError("simulated failure")
                            except ValueError as err:
                                assert str(err)=="simulated failure"
                        else:
                            controller=burst.FirstOpen(pid,created,timeout=.05 if case=="timeout" else 3)
                            try:
                                if case=="warm":controller.log("warm-command",module="Text")
                                else:controller.begin("Text")
                                assert started.wait(3)
                                during=worker.priority()
                                if case=="external":
                                    wp.SetPriorityClass(handle,wp.BELOW_NORMAL_PRIORITY_CLASS)
                                if case=="overlap":
                                    controller.begin("UI")
                                    assert second.wait(3)
                                    assert worker.priority()==ABOVE
                                    controller.end("Text")
                                    assert controller.expected=="UI"
                                    controller.end("UI")
                                elif case=="ready":
                                    controller.observe("Text - [Test] - StarCraft II Editor",ready=True)
                                    assert finished.wait(3)
                                    controller.begin("Text")
                                    assert controller.expected is None
                                elif case=="warm":
                                    controller.log("warm-ready",module="Text")
                                    assert finished.wait(3)
                                elif case=="timeout":
                                    assert finished.wait(3)
                                    assert controller.expected is None
                            finally:
                                controller.close()
                            assert not controller.thread.is_alive()
                        after=worker.priority()
                        expected=wp.BELOW_NORMAL_PRIORITY_CLASS if case=="external" else initial
                        assert after==expected,(case,after,expected)
                        if case not in ("disabled","pid_mismatch"):
                            assert during==ABOVE
                        assert visits==([] if case in ("disabled","pid_mismatch") else
                                        ["Text","UI"] if case=="overlap" else ["Text"])
                        records.append(dict(case=case,iteration=iteration,original=initial,
                            during=during,after=after,expected=expected,visits=len(visits),
                            ms=1000*(time.perf_counter()-before)))
                finally:
                    wp.SetPriorityClass(handle,NORMAL)
        data={}
        with opening_cpu(pid,created,True,data):
            assert worker.priority()==ABOVE
            worker.send("exit")
            worker.p.wait(timeout=5)
        assert data.get("workerExited") is True
    save(dest/"data.csv",records)
    meta.update(end=utc(),checks=len(records),exited=data["workerExited"])
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    print(len(records),data)
if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("--iterations",type=int,default=21)
    args=p.parse_args()
    verify(OUT/args.name,args.iterations)
