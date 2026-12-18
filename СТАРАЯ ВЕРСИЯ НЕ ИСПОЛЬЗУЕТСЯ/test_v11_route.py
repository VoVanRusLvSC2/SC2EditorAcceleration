"""Primary measurement rehearsal on our isolated, nongraphical test executable only."""

import json
import subprocess
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import patch
from uuid import uuid4

import bench_primary_v11 as real
from bench_v11_events import LAB, ROOT, isolated
from v11_preflight import advance, quiet_ready
from v11_series import InvalidRun, enforce
from v11_session_stats import busy_percent
from v11_watch import Clock


class Checks(unittest.TestCase):
    def test_quiet(self):
        state = {}
        for t in range(0, 122, 2):
            advance(state, [], t, t)
        self.assertTrue(quiet_ready(state, 120, 120))
        self.assertFalse(quiet_ready(state, 133, 132))
        self.assertFalse(quiet_ready(state, 119, 120))
        advance(state, ["game"], 121, 121)
        self.assertFalse(quiet_ready(state, 121, 121))
        advance(state, [], 122, 122)
        self.assertFalse(quiet_ready(state, 122, 122))
        advance(state, [], 255, 255)
        self.assertFalse(quiet_ready(state, 255, 255))

    def test_load(self):
        a = dict(idle=2, kernel_including_idle=8, user=12)
        b = dict(idle=5, kernel_including_idle=16, user=16)
        self.assertEqual(busy_percent(a, b), 75)
        self.assertIsNone(busy_percent(a, a))

    def test_start_guard(self):
        with (
            patch.object(real, "eligible", side_effect=InvalidRun("occupied")),
            patch.object(real.SERIES, "reserve") as reserve,
        ):
            for variant, disabled in [
                ("stock", None),
                ("stock", real.CONTROL_FLAGS[0]),
                ("V11-control", None),
                ("V11-control", "UNKNOWN"),
            ]:
                with self.assertRaises(InvalidRun):
                    real.run(variant, disabled)
            reserve.assert_not_called()


def once(fault):
    expected = {
        1: "Different document in owned editor",
        2: "Ambiguous document frames",
        3: "Document frame disappeared after response",
        5: "Non-whitelisted dialog observed",
    }
    exe = ROOT / ".work/route11.exe"
    private = LAB / uuid4().hex
    private.mkdir(parents=True, exist_ok=False)
    record = dict(variant="stock", editorSHA=real.base.SUPPORTED)
    with isolated() as (desk, name), ExitStack() as stack:
        si = real.process.STARTUPINFO()
        si.lpDesktop = "WinSta0\\" + name
        job = real.base.prepare_job()
        owner = real.Owned(job, record, desk, private, private / "Synthetic.SC2Map", ROOT)
        stack.callback(owner.close)
        owner.origin = Clock()
        argv = [str(exe), name, str(fault)]
        handle, thread, pid, tid = real.process.CreateProcess(
            str(exe),
            subprocess.list2cmdline(argv),
            None,
            None,
            False,
            subprocess.CREATE_NO_WINDOW | real.process.CREATE_SUSPENDED,
            None,
            str(private),
            si,
        )
        owner.parent = owner.handle = handle
        owner.pid, owner.tid = pid, tid
        try:
            try:
                real.jobs.AssignProcessToJobObject(job, handle)
            except Exception:
                real.process.TerminateProcess(handle, 1)
                raise
            enforce(
                real.jobs.IsProcessInJob(handle, job) and real.process_path(handle).samefile(exe),
                "Fixture identity failed",
            )
            owner.created = real.times(real.process_times, int(handle))[0]
            real.process.ResumeThread(thread)
        finally:
            thread.Close()
        # Never pass this rehearsal through production admission or the real launch function.
        # The executable refuses Default, and its own job and image were checked above.
        stack.enter_context(patch.object(real.base, "interactive", return_value=desk))
        stack.enter_context(patch.object(real.base, "other_work", return_value=[]))
        stack.enter_context(patch.object(real.base, "editors", return_value={pid}))
        stack.enter_context(patch.object(real, "display"))
        if fault == 5:
            previous = owner.guard

            def check_dialog(snapshot):
                previous(snapshot)
                if snapshot.blocked and owner.view.work["dialog_unknown"]:
                    raise InvalidRun("Non-whitelisted dialog observed")
                enforce(not owner.view.work["dialog_unknown"], "Unknown dialog admitted")

            owner.guard = check_dialog
        try:
            owner.measure()
        except InvalidRun as reason:
            if not fault or expected[fault] != str(reason):
                raise
            enforce(
                len(record["steps"]) == 2 and record["steps"][-1]["error"], "Missing partial result"
            )
            return dict(fault=fault, observed=str(reason), partial=record["steps"][-1])
        enforce(fault in (0, 4) and record["normalExit"], "Uncaught synthetic fault")
        if fault == 4:
            enforce(
                record["observer"]["observer"].get("dialog_messages", 0) > 1,
                "No modeless Messages test",
            )
        steps = record["steps"]
        enforce(tuple(r["module"] for r in steps) == real.COMMANDS, "Wrong module order")
        enforce(
            [r["route"] for r in steps]
            == ["launch", "first-open", "first-show", "first-open"] + ["return"] * 5,
            "Incorrect lifecycle",
        )
        enforce(
            all(r["confirmed"] and not r["verified"] for r in steps),
            "Incorrect useful time from a structural probe",
        )
        for r in steps:
            if r["module"] in ("Text", "Data"):
                enforce(r["proof"]["list_checks"][0]["selected"], "No selected row")
            else:
                enforce(
                    r["proof"].get("caret_verified") or r["proof"].get("root_already_selected"),
                    "Missing selected node",
                )
        return dict(
            fault=fault, steps=steps, counters=record["counters"], observer=record["observer"]
        )


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--save", type=Path)
    opt = parser.parse_args()
    if opt.save:
        results = [once(i) for i in range(6)]
        with opt.save.open("x", encoding="utf8", newline="\n") as out:
            json.dump(results, out, indent=2)
            out.write("\n")
        print("Private rehearsals passed")
    else:
        unittest.main(argv=["route"])
