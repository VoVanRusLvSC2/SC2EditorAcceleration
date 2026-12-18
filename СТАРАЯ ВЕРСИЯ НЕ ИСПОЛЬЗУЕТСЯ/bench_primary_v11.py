"""One supervised launch on WinSta0\\Default. No unattended loop. Private records stay in .work."""

import argparse
import ctypes as c
import json
import shutil
import subprocess
import sys
import threading
import time
from collections import Counter
from dataclasses import asdict
from pathlib import Path
from uuid import uuid4

import bench_primary_v10 as base
import modules as win
from launch_evidence import catalog_records, classify
from v11_clock import Anchor
from v11_metrics import process_times, times
from v11_preflight import (
    FILES,
    ORIGINAL,
    RELEASE,
    SERIES,
    V10,
    display,
    eligible,
    identity,
)
from v11_primary_step import PrimaryStep
from v11_profile import Page
from v11_readiness import InvalidRun, Route
from v11_series import DEADLINE_S, ROUTE, enforce, stamp, update
from v11_session_stats import Session, power, process_path, running, system_sample
from v11_watch import Clock, EventStream, WindowView

process = base.process
events = base.events
jobs = base.jobs
api = base.api
COMMANDS = ROUTE + ROUTE + ("Text",)
CONTROL_FLAGS = (
    "SC2_V11_TREE_BATCH",
    "SC2_V11_UI",
    "SC2_V11_TRIGGERS",
    "SC2_V11_PRIORITY",
    "SC2_V11_LAUNCH",
    "SC2_V11_INDEX",
    "SC2_V11_POLL",
    "SC2_V11_LABELS",
    "SC2_V11_DATA",
    "SC2_V11_DISPATCH",
)


def command(variant, folder, document, disabled):
    build = V10 if variant == "V10" else RELEASE
    cmd, env = base.configuration(variant, build, document, "Text", folder)
    for k in list(env):
        if k.startswith(("DXVK_", "VK_", "SC2_NATIVE_", "SC2_V11_")):
            del env[k]
    if variant != "stock":
        enforce(
            Path(cmd[0]).samefile(build / FILES[0])
            and cmd[1:] == ["--module", "Text", str(document)],
            "Unexpected accelerated invocation",
        )
        exe = Path(sys.executable).with_name("pythonw.exe").resolve(strict=True)
        cmd = [
            str(exe),
            "-B",
            "-X",
            "utf8",
            str((build / "editor_start.py").resolve(strict=True)),
            *cmd[1:],
        ]
        env["SC2_ACCEL_CACHE"] = str(folder / "cache")
        tmp = folder / "temp"
        tmp.mkdir(exist_ok=False)
        env.update(TEMP=str(tmp), TMP=str(tmp))
        env["PYTHONDONTWRITEBYTECODE"] = "1"
    else:
        enforce(
            Path(cmd[0]).samefile(base.EXE)
            and cmd[1:] == ["-product", "SC2", "-loadfile", str(document), "-modtext"],
            "Unexpected stock invocation",
        )
    if disabled:
        enforce(variant == "V11-control" and disabled in CONTROL_FLAGS, "Unsupported control")
        env[disabled] = "0"
    else:
        enforce(variant != "V11-control", "Specify one control")
    return cmd, env, build


def receipts(folder):
    return [json.loads(s) for s in base.lines(folder / "launch.jsonl") if s.endswith("}")]


def check_dll(handle, variant, build):
    paths = [
        Path(process.GetModuleFileNameEx(handle, m)) for m in process.EnumProcessModules(handle)
    ]
    found = [
        p
        for p in paths
        if p.name.casefold()
        in ("sc2editorcatalog.dll", "sc2editoraccelerator.dll", "sc2nativebridge.dll")
    ]
    if variant == "stock":
        return not found
    return len(found) == 1 and found[0].samefile(build / FILES[1])


class Owned:
    def __init__(self, job, record, desk, directory, doc, build):
        self.job = job
        self.record = record
        self.desk = desk
        self.directory = directory
        self.doc = doc
        self.build = build
        self.parent = self.handle = None
        self.pid = self.tid = self.created = None
        self.origin = None
        self.variant = record["variant"]
        self.stats = None
        self.view = None
        self.since = 0
        self.next_health = 0
        self.next_sample = 0
        self.stalls = {}
        self.frames = {}
        self.targets = {}
        self.page = None
        self.last = None
        self.record.update(steps=[], concurrent=[], busy=[], normalExit=False, driverOK=False)

    def save(self):
        update(self.directory / "result.json", self.record)

    def elapsed(self):
        return (Clock() - self.origin) * 1e-9

    def assign(self, cmd, env):
        si = process.STARTUPINFO()
        si.lpDesktop = "WinSta0\\Default"
        base.interactive()
        display()
        enforce(not base.other_work(), "Desktop became busy before launch")
        self.record.update(startUTC=stamp(), power=power(), system_start=system_sample())
        self.origin = Clock()
        self.record["anchor"] = asdict(Anchor.capture(self.origin))
        self.parent, thread, launcher, tid = process.CreateProcess(
            cmd[0],
            subprocess.list2cmdline(cmd),
            None,
            None,
            False,
            subprocess.CREATE_NO_WINDOW | process.CREATE_SUSPENDED,
            env,
            str(Path(cmd[0]).parent if self.variant == "stock" else self.build),
            si,
        )
        try:
            try:
                jobs.AssignProcessToJobObject(self.job, self.parent)
            except Exception:
                process.TerminateProcess(self.parent, 1)
                raise
            enforce(jobs.IsProcessInJob(self.parent, self.job), "Launcher outside job")
            process.ResumeThread(thread)
        finally:
            thread.Close()
        if self.variant == "stock":
            self.pid, self.tid, self.handle = launcher, tid, self.parent
        else:
            while self.elapsed() < 15:
                created = [ev for ev in receipts(self.directory) if ev["event"] == "editor-created"]
                if created:
                    enforce(len(created) == 1 and created[0].get("tid"), "Ambiguous editor receipt")
                    self.pid, self.tid = created[0]["pid"], created[0]["tid"]
                    break
                enforce("game" not in base.other_work(), "Game started during launch")
                time.sleep(0.015)
            else:
                raise InvalidRun("No editor creation receipt")
            self.handle = api.OpenProcess(0x100000 | 0x0400 | 0x0010, False, self.pid)
        enforce(
            jobs.IsProcessInJob(self.handle, self.job) and running(self.handle),
            "Editor outside job",
        )
        enforce(process_path(self.handle).samefile(base.EXE), "Wrong image")
        self.created = times(process_times, int(self.handle))[0]
        self.record.update(
            pidVerified=True,
            editorCreated_s=self.created / 1e7 - 11644473600 - time.time() + self.elapsed(),
            process_observed_ns=Clock() - self.origin,
        )
        self.save()

    def verify_identity(self):
        enforce(
            running(self.handle)
            and self.created == times(process_times, int(self.handle))[0]
            and jobs.IsProcessInJob(self.handle, self.job),
            "Changed or exited editor",
        )

    def verify_modules(self):
        self.verify_identity()
        enforce(base.editors() == {self.pid}, "Unexpected editor count")
        enforce(check_dll(self.handle, self.variant, self.build), "Catalog library mismatch")
        self.record["librariesVerified"] = True
        self.record.setdefault("verified_libraries_ns", []).append(Clock() - self.origin)

    def health(self, force=False):
        self.verify_identity()
        t = self.elapsed()
        enforce(t < 151, "Run deadline")
        if t >= self.next_health or force:
            display()
            base.interactive()
            other = base.other_work(self.pid)
            if other:
                self.record["concurrent"].append(dict(at=t, work=other))
                raise InvalidRun("Desktop no longer free")
            self.next_health = t + 0.65
        if t >= self.next_sample:
            self.stats.sample("periodic")
            self.next_sample = t + 0.12

    def guard(self, snap):
        self.health()
        t = self.elapsed()
        for f in snap.frames:
            enforce(f.document == self.doc.name.casefold(), "Different document in owned editor")
            enforce(
                not f.visible or f.module in ROUTE or (f.module == "Messages" and not f.menu),
                "Unexpected visible module",
            )
        if t < self.since and not snap.blocked:
            return
        self.since = t + 0.18
        pending = set()
        for hwnd, title in win.frames(self.desk, self.pid, False):
            cls = base.verified_window_class(hwnd, self.pid)
            if cls is None:
                continue
            self.record.setdefault("firstWindow", self.elapsed())
            enforce(
                not title.startswith(("Terrain - ", "Cutscenes - ")), "Unexpected graphics module"
            )
            if cls == "#32770" and title.casefold() in (
                "error",
                "ошибка",
                "starcraft ii error",
                "starcraft ii editor error",
            ):
                raise InvalidRun("Editor error dialog")
            if not base.hung(hwnd):
                continue
            pending.add(hwnd)
            if hwnd not in self.stalls:
                item = dict(at=t, document=bool(win.map_caption(title)))
                self.stalls[hwnd] = item
                self.record["busy"].append(item)
            value = c.c_size_t()
            if win.send_timeout(hwnd, 0, 0, 0, 1, 100, c.byref(value)):
                pending.remove(hwnd)
            else:
                enforce(t - self.stalls[hwnd]["at"] < 5, "Sustained Windows hang")
        for hwnd in list(self.stalls):
            if hwnd not in pending:
                self.stalls.pop(hwnd)["cleared"] = self.elapsed()

    def current(self):
        self.health(force=True)
        self.view.stream.confirm()
        observed = self.view.collect()
        self.guard(observed)
        visible = [
            f for f in observed.frames if f.visible and f.enabled and not f.iconic and f.menu
        ]
        enforce(
            not observed.blocked
            and visible
            and self.last
            and visible[0].window == self.last.window
            and self.view.still_matches(self.last),
            "Origin frame unavailable",
        )
        return self.last.window.hwnd

    def transition(self, mod):
        enforce(mod in ROUTE, "Unexpected request")
        reference = self.frames.get(mod)
        if self.last is None:
            enforce(mod == "Text", "Expected direct Text start")
            route = Route.LAUNCH
            start = self.origin
            first = 0
        else:
            h = self.current()
            enforce(self.last.module != mod, "Already showing target")
            route = Route.RETURN if reference else Route.OPEN
            if reference is None:
                existing = [
                    f.window
                    for f in self.view.collect().frames
                    if f.module == mod
                    and f.document == self.doc.name.casefold()
                    and not f.visible
                    and f.menu
                ]
                enforce(len(existing) <= 1, "Ambiguous hidden frames")
                if existing:
                    route, reference = Route.SHOW, existing[0]
            cmd = base.command_id(h, {"module", "modules", "модуль", "модули"}, {mod.casefold()})
            enforce(cmd is not None, "No module command")
            enforce(self.view.still_matches(self.last), "Document changed")
            first = self.stats.sample("before-" + mod, self.last)
            start = Clock()
            enforce(win.post(h, 0x111, cmd, 0), "Cannot post module command")
        markers = {}

        def sample(label, frame):
            markers[label] = self.stats.sample(mod + "-" + label, frame)

        step = PrimaryStep(
            self.view, self.doc.name, mod, start, route, reference, self.guard, sample
        )
        complete = False
        try:
            frame = step.execute(select=route is not Route.RETURN and mod in ("UI", "Triggers"))
            self.last = frame
            self.frames[mod] = frame.window
            if step.child_key and self.view.stream.same(step.child_key):
                self.targets[step.child_key.hwnd] = mod
            self.record["defaultDesktop"] = True
            complete = True
        finally:
            row = step.report()
            row.update(command_ns=start - self.origin, firstSample=first, samples=markers)
            if not complete:
                row["error"] = "incomplete"
            self.record["steps"].append(row)
            self.save()
        row["toReply"] = self.stats.diff(first, markers["reply"])
        self.save()
        print(
            self.variant,
            mod,
            route.value,
            "response ms",
            round(row["offset_ns"]["reply"] / 1e6, 2),
            "probe",
            row["proof"]["probe"],
            flush=True,
        )

    def verify_launch(self):
        self.verify_modules()
        launch = receipts(self.directory)
        lines = base.lines(self.directory / "catalog.log")
        if self.page:
            enforce(not lines, "Duplicate catalog streams")
            lines = self.page.logs(self.pid, self.tid)
            self.record["profile_before_exit"] = self.page.snapshot(
                self.pid, self.tid, self.origin, self.targets, finished=False
            )
        end = Clock() * 1e-9
        origin = self.origin * 1e-9
        rows = list(catalog_records(lines, self.pid, self.tid))
        count = Counter(r[3] for r in rows)
        self.record["catalog"] = dict(count)
        self.record["catalog_time"] = [
            dict(tick_ms=t, id=code, event=name, n=n, param=value)
            for t, _, code, name, n, value in rows
            if name
            in (
                "extension-ready",
                "label-start",
                "attached-ui",
                "attached-triggers",
                "attached-widths",
                "tree-end",
                "label-fallback",
                "module-probe",
                "insert-count",
                "label-index",
            )
        ]
        allowed = {
            "python-entry",
            "editor-identity",
            "command-ready",
            "archive-primed",
            "compatibility",
            "editor-created",
            "hook-registered",
            "catalog-wait",
            "catalog-idle",
            "picker-imported",
            "first-open-priority",
            "priority-restored",
            "anchor-ready",
            "poll",
            "index-complete",
            "index-start",
            "search-complete",
            "anchor-update",
            "picker-unavailable",
            "priority-request",
            "priority-begin",
            "priority-end",
            "helper-quiet",
            "helper-resumed",
            "file-read-begin",
            "file-read-end",
            "hash-begin",
            "hash-end",
            "index-ready",
            "first-open-complete",
            "scan-paused",
            "scan-resumed",
        }
        self.record["launch"] = [
            dict(
                event=e["event"],
                at_ns=round(e["qpc"] * 1e9) - self.origin,
                **{
                    k: e[k]
                    for k in ("wakeups", "priority", "blocks", "bytes", "code", "attempt", "status")
                    if k in e and type(e[k]) is int
                },
                module=e.get("module") if e.get("module") in ROUTE else None,
            )
            for e in launch
            if e["event"] in allowed and e.get("pid", self.pid) == self.pid
        ]
        variant = "stock" if self.variant == "stock" else "V10"
        result = {
            m: classify(
                variant,
                m,
                self.pid,
                launch,
                lines,
                origin,
                end,
                self.record["editorSHA"],
                base.SUPPORTED,
            )
            for m in ROUTE
        }
        self.record["proof"] = result
        enforce(all(x["launchVerified"] for x in result.values()), "Unverified launch")
        if self.variant != "stock":
            enforce(
                count["extension-ready"] and result["Text"]["observerVerified"],
                "Catalog activation unverified",
            )

    def finish(self):
        h = self.current()
        leave = base.command_id(h, {"file", "файл"}, {"exit", "exit editor", "выход"})
        enforce(self.view.still_matches(self.last), "Document changed before closing")
        enforce(
            win.post(h, 0x111, leave, 0) if leave is not None else win.post(h, 0x10, 0, 0),
            "Cannot request exit",
        )
        deadline = self.elapsed() + 14
        closed = {h}
        while events.WaitForSingleObject(self.handle, 800) != 0 and self.elapsed() < deadline:
            display()
            observed = self.view.collect()
            if observed.blocked:
                self.record["exitDialog"] = dict(at=self.elapsed(), counts=self.view.blockers)
                self.save()
                raise InvalidRun("Dialog on exit")
            for frame in observed.frames:
                key = frame.window
                if key.hwnd in closed or not frame.visible or not frame.menu:
                    continue
                enforce(
                    frame.document == self.doc.name.casefold()
                    and frame.module in self.frames
                    and key == self.frames[frame.module]
                    and self.view.still_matches(frame),
                    "Changed document during exit",
                )
                closed.add(key.hwnd)
                enforce(win.post(key.hwnd, 0x10, 0, 0), "Cannot close known frame")
                break
        enforce(not running(self.handle), "Editor exit timeout")
        enforce(process.GetExitCodeProcess(self.handle) == 0, "Nonzero editor exit")
        self.record.update(normalExit=True, exit_ns=Clock() - self.origin)
        if self.variant != "stock":
            until = self.elapsed() + 3
            while self.elapsed() < until and "observer-ended" not in {
                e["event"] for e in receipts(self.directory)
            }:
                time.sleep(0.025)
            self.record["observerEnded"] = any(
                e["event"] == "observer-ended" and e.get("pid") == self.pid
                for e in receipts(self.directory)
            )

    def measure(self):
        with (
            Session(self.job, self.handle, self.pid, self.created, self.tid, self.origin) as stats,
            EventStream(self.pid, self.created, mode="poll") as stream,
        ):
            self.stats = stats
            self.view = WindowView(stream, self.desk)
            try:
                if self.variant != "stock":
                    stats.find_helper()
                stats.sample("observed")
                for i, mod in enumerate(COMMANDS):
                    self.transition(mod)
                    if i == 0:
                        self.verify_modules()
                        if self.variant != "stock":
                            stats.find_helper()
                self.verify_launch()
                stats.sample("end")
                self.save()
                self.finish()
                if self.page:
                    self.record["profile"] = self.page.snapshot(
                        self.pid, self.tid, self.origin, self.targets, finished=True
                    )
                    self.record.pop("profile_before_exit", None)
            finally:
                self.record.update(observer=self.view.summary(), counters=stats.emit())
                self.save()

    def close(self):
        self.job.Close()
        if self.page:
            self.page.close()
        if self.handle:
            events.WaitForSingleObject(self.handle, 1200)
            if self.handle is not self.parent:
                self.handle.Close()
        if self.parent:
            self.parent.Close()


def run(variant, disabled=None):
    enforce(
        (variant == "V11-control") == bool(disabled)
        and (not disabled or disabled in CONTROL_FLAGS),
        "Use one independent control only for the last V11-control attempt",
    )
    inputs, index, desk = eligible(variant, launch=True)
    directory, r = SERIES.reserve(variant, inputs)
    doc = directory / ("Check" + uuid4().hex + ".SC2Map")
    owner = timer = None
    t = time.monotonic()
    try:
        enforce(r["index"] == index, "Concurrent reservation")
        shutil.copyfile(ORIGINAL, doc)
        enforce(base.digest(doc) == r["mapSHA"], "Wrong map copy")
        cmd, env, build = command(variant, directory, doc, disabled)
        job = base.prepare_job()
        owner = Owned(job, r, desk, directory, doc, build)
        if variant in ("V11", "V11-control"):
            owner.page = Page()
            env["SC2_V11_PROFILE"] = owner.page.name
            env["SC2_V11_PROFILE_DETAIL"] = "0"
        r["disabled"] = disabled
        owner.save()
        timer = threading.Timer(DEADLINE_S, jobs.TerminateJobObject, args=(job, 124))
        timer.daemon = True
        timer.start()
        owner.assign(cmd, env)
        owner.measure()
    except BaseException as e:
        r["error"] = str(e)[:160] if isinstance(e, InvalidRun) else type(e).__name__
        SERIES.stop("Interrupted supervised measurement")
        raise
    finally:
        if timer is not None:
            timer.cancel()
            if timer.ident is not None:
                timer.join(1)
        if owner is not None:
            owner.close()
        r.update(
            closedUnix=time.time(),
            closedClock=time.monotonic(),
            duration=time.monotonic() - t,
            endUTC=stamp(),
        )
        update(directory / "result.json", r)
        try:
            display()
            r["driverOK"] = True
            r["sourceOK"] = base.digest(ORIGINAL) == r["mapSHA"]
            r["copyOK"] = doc.exists() and base.digest(doc) == r["mapSHA"]
            r["inputsOK"] = identity(variant) == inputs
            r["clean"] = bool(
                r.get("normalExit")
                and not r.get("error")
                and not r.get("concurrent")
                and r["duration"] < 180
                and r["copyOK"]
                and r["sourceOK"]
                and r["inputsOK"]
                and len(r["steps"]) == len(COMMANDS)
                and all(x["confirmed"] for x in r["steps"])
            )
        finally:
            update(directory / "result.json", r)
            if not r["clean"]:
                SERIES.stop("Attempt failed verification")
    enforce(r["clean"], "Incomplete measurement")
    SERIES.prior()
    print(variant, "complete", round(r["duration"], 2), "s", flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("variant", choices=("stock", "V10", "V11", "V11-control"))
    p.add_argument("--disabled", choices=CONTROL_FLAGS)
    p.add_argument("--supervised", action="store_true")
    args = p.parse_args()
    if args.supervised:
        run(args.variant, args.disabled)
    else:
        inputs, index, desk = eligible(args.variant)
        print("Eligible slot", index, "no launch requested")
