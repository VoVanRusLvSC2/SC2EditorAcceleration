"""Private SC2EditorToolkit API instance. No requests to an existing worker."""
import argparse
import contextlib
from functools import lru_cache
from collections import OrderedDict
import json
import hashlib
import threading
import os
from project_paths import ROOT, dependency_path
import subprocess
import sys
import msvcrt
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path
from core import CACHE, GAME

DEFAULT = ROOT / ".work/SC2EditorToolkit"
TOOL = dependency_path("SC2_NATIVE_TOOLKIT", DEFAULT) / "SC2NativeAPI.exe"


SDK = ROOT / ".work/sdk-launch-v7"
if not (SDK/"bin-release/HiddenEditorHost.exe").is_file() or not (SDK/"app/hidden_api.py").is_file():
    SDK = ROOT / ".work/sdk-v5"
if not (SDK/"bin-release/HiddenEditorHost.exe").is_file() or not (SDK/"app/hidden_api.py").is_file():
    SDK = ROOT / ".work/sdk"

@lru_cache(maxsize=16)
def compile_locale(path, source_digest):
    """Match the saved index's Russian locale, including maps with no enUS category labels."""
    from archive import read_entry
    try:
        table=read_entry(path,"ruRU.SC2Data/LocalizedData/TriggerStrings.txt")
        if table.decode("utf-8-sig").strip():
            return "ruRU"
    except (OSError,ValueError):
        pass
    return "enUS"


def local_sdk():
    return not os.getenv("SC2_NATIVE_TOOLKIT") and (SDK/"bin-release/HiddenEditorHost.exe").is_file() and (SDK/"app/hidden_api.py").is_file()

@contextlib.contextmanager
def shader_cache(environment):
    # DXVK owns its file formats. Allow only one active writer per cache directory.
    path = CACHE/"dxvk-3.1.1"
    path.mkdir(parents=True,exist_ok=True)
    with (path/".lease").open("a+b") as lease:
        lease.seek(0)
        try:
            msvcrt.locking(lease.fileno(),msvcrt.LK_NBLCK,1)
        except OSError:
            yield
        else:
            try:
                environment["SC2_ACCEL_SHADER_CACHE"] = str(path)
                yield
            finally:
                lease.seek(0)
                msvcrt.locking(lease.fileno(),msvcrt.LK_UNLCK,1)

@contextlib.contextmanager
def worker():
    work = Path(os.environ.get("SC2_ACCEL_WORKER_DIR",CACHE / "workers"))
    work.mkdir(parents=True, exist_ok=True)
    session = Path(tempfile.mkdtemp(prefix="run-", dir=work))
    temp = CACHE.parent/"temp"
    temp.mkdir(parents=True,exist_ok=True)
    env = dict(os.environ,TEMP=str(temp),TMP=str(temp))
    args = [TOOL]
    if local_sdk():
        args = [sys.executable,SDK/"app/hidden_api.py"]
        env.setdefault("SC2_NATIVE_BIN",str(SDK/"bin-release"))
    env.pop("SC2_ACCEL_SHADER_CACHE",None)
    lease = shader_cache(env) if local_sdk() and os.getenv("SC2_ACCEL_PRIVATE_SHADER_CACHE") != "1" else contextlib.nullcontext()
    with lease:
        with serve(args,session,env) as connection:
            yield connection


def failure_response(error,route,args):
    raw=error.read()
    # Toolkit sends a completed negative compilation as HTTP 422. Preserve
    # only a matching failed job, never a transport or validation failure.
    if error.code==422 and route=="/jobs/wait" and args and args.get("job_id"):
        try:
            job=json.loads(raw)
        except (ValueError,UnicodeError):
            job=None
        if (isinstance(job,dict) and job.get("jobId")==args["job_id"]
                and job.get("operation")=="compile_current" and job.get("status")=="FAILED"
                and isinstance(job.get("result"),dict) and job["result"].get("status")=="FAILED"):
            return job
    raise RuntimeError(raw.decode("utf8","replace")[:2000]) from error


@contextlib.contextmanager
def serve(args,session,env):
    proc = subprocess.Popen([*args, "serve", "--port", "0", "--work", session, "--editor", GAME],env=env,
                            creationflags=subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS)
    info = None

    def post(route, args, timeout=1200):
        request = urllib.request.Request(info["url"].rstrip("/") + route, None if args is None else json.dumps(args).encode(),
                                         {"Content-Type": "application/json", "X-SC2-Token": info["token"]})
        try:
            with urllib.request.urlopen(request, timeout=timeout) as response:
                result = json.load(response)
        except urllib.error.HTTPError as error:
            return failure_response(error,route,args)
        if result.get("ok") is False or result.get("error"):
            raise RuntimeError(str(result)[:2000])
        return result

    try:
        until = time.monotonic() + 60
        while time.monotonic() < until and proc.poll() is None:
            try:
                info = json.loads((session / "api-info.json").read_bytes())
                break
            except (OSError, ValueError):
                time.sleep(.2)
        if not info:
            raise RuntimeError("Toolkit не создал отдельный API")
        yield post, session
    finally:
        if info and proc.poll() is None:
            try:
                post("/shutdown", {}, 90)
            except (OSError, RuntimeError):
                if proc.poll() is None:
                    raise
        if not info and proc.poll() is None:
            proc.terminate()
        proc.wait(timeout=90)


class WarmEditor:
    """One owned private Editor, serialized calls, reused only for identical saved bytes."""
    def __init__(self, with_picker=False):
        self.with_picker = with_picker
        self.picker = None
        self.lock = threading.RLock()
        self.owner = self.key = self.post = self.session = self.receipt = None
        self.current_job = None
        self.data_snapshots = OrderedDict()
        self.scene_frames = OrderedDict()
        self.frame_hashes = {}
        self.scene_loaded = False

    def stop_picker(self):
        if self.picker is not None:
            import win32event
            import win32api
            if win32event.WaitForSingleObject(self.picker, 0) == 258:
                win32api.TerminateProcess(self.picker, 0)
            self.picker.Close()
            self.picker = None

    def attach_picker(self, path):
        if self.with_picker:
            from direct_open import launch_picker
            self.picker = launch_picker(self.receipt["pid"], path, self.receipt, self.session)

    def invalidate(self):
        with self.lock:
            self.data_snapshots.clear()
            self.clear_scene()

    def clear_scene(self):
        self.scene_loaded = False
        self.scene_frames.clear()
        self.frame_hashes.clear()

    def close(self):
        with self.lock:
            self.stop_picker()
            self.invalidate()
            owner, self.owner = self.owner, None
            self.key = self.post = self.session = self.receipt = None
            if owner:
                owner.__exit__(None, None, None)

    def prepare(self, path, backend, initial=None):
        with self.lock:
            path = Path(path).resolve(strict=True)
            with path.open("rb") as stream:
                key = (path, hashlib.file_digest(stream, "sha256").digest(), backend)
            if self.owner and self.key and self.key[2] == backend:
                try:
                    health = self.post("/health", None, 3)
                except (OSError, RuntimeError):
                    health = {}
                alive = (health.get("workerRunning") and health.get("instanceId") == self.receipt.get("instanceId")
                         and health.get("renderBackend") == backend)
                if alive and self.key == key:
                    return True
                if alive:
                    self.stop_picker()
                    self.invalidate()
                    self.key = None
                    try:
                        self.post("/open", {"map":str(path)})
                    except Exception:
                        self.close()
                        raise
                    self.attach_picker(path)
                    self.key = key
                    return False
            self.close()
            owner = worker()
            self.post, self.session = owner.__enter__()
            self.owner = owner
            try:
                options = {"template":str(path),"render_backend":backend}
                if initial and local_sdk():
                    from direct_open import FLAGS
                    options.update(startup_module=FLAGS[initial][3:].replace("trigger","triggers"),view_only=True)
                self.receipt = self.post("/editor/start", options)
                if self.receipt.get("renderBackend") != backend:
                    raise RuntimeError("Toolkit вернул другой графический режим")
                self.attach_picker(path)
                self.key = key
            except Exception:
                self.close()
                raise
            return False

    def current_copy_matches(self):
        try:
            state = json.loads((self.session / "worker.json").read_text("utf-8-sig"))
            current = Path(state["documentPath"]).resolve(strict=True)
            if (state.get("pid") != self.receipt["pid"]
                    or state.get("instanceId") != self.receipt["instanceId"]
                    or current.name.casefold() != state.get("currentDocument", "").casefold()
                    or not current.is_relative_to(self.session.resolve())):
                return False
            with current.open("rb") as stream:
                return hashlib.file_digest(stream, "sha256").digest() == self.key[1]
        except (OSError, KeyError, TypeError, ValueError):
            return False

    def job(self, name, args, seconds):
        response = self.post("/jobs/submit", {"operation":name,"arguments":args,"timeout_seconds":seconds})
        job = response.get("job",response)
        ident = job["jobId"]
        self.current_job = (self.post, ident)
        try:
            while True:
                status = self.post("/jobs/wait", {"job_id":ident,"wait_ms":5000}, 15)
                job = status.get("job",status)
                if job["status"] == "SUCCEEDED":
                    return job["result"]
                if name=="compile_current" and job["status"]=="FAILED":
                    # Preserve compiler error counts and stages without treating the job as passed.
                    error_result=job.get("result")
                    if isinstance(error_result,dict) and error_result.get("status")=="FAILED":
                        return error_result
                if job["status"] not in ("QUEUED","RUNNING"):
                    raise RuntimeError(f'{name}: {job["status"]} · {str(job.get("error",""))[:300]}')

        finally:
            self.current_job = None

    def cancel(self):
        current = self.current_job
        if current:
            post, ident = current
            post("/jobs/cancel", {"job_id":ident}, 15)

    def warm_windows(self, path, backend, preferred, stop):
        from modules import modules
        opened = []
        with self.lock:
            if stop.is_set():
                return opened
            self.prepare(path,backend,"Triggers")
            if stop.is_set():
                return opened
            names = modules(self.session,self.receipt)
            for name in dict.fromkeys([preferred,*names]):
                if stop.is_set():
                    return opened
                if name in names:
                    modules(self.session,self.receipt,name)
                    opened.append(name)
            if preferred in opened and opened[-1] != preferred and not stop.is_set():
                modules(self.session,self.receipt,preferred)
        return opened

    def execute(self, path, backend, operation, row=None, module=None, scene=None, camera=None, time_ms=0):
        with self.lock:
            began=time.perf_counter()
            initial = module if operation=="module" else {"prewarm":"Data","data":"Data","triggers":"Triggers"}.get(operation)
            if initial == "Overview Manager" or (initial == "Cutscenes" and backend == "vulkan"):
                initial = "Triggers"
            self.prepare(path,backend,initial)
            if operation in ("modules","module","prewarm","prewarm_all"):
                from modules import modules
                if operation == "modules":
                    return {"modules":modules(self.session,self.receipt)}
                names = ["Data","Cutscenes"] if operation == "prewarm" else [module]
                if operation == "prewarm_all":
                    names = modules(self.session,self.receipt)
                return {"opened":[modules(self.session,self.receipt,name) for name in names]}
            if operation == "scene":
                self.clear_scene()
                result = self.post("/cutscene/open",{"scene":str(Path(scene).resolve(strict=True))})
                self.scene_loaded = result.get("outcome") == "completed" or result.get("status") in ("CUTSCENE_READY","CUTSCENE_OPEN")
                return result
            if operation == "frame":
                if not self.scene_loaded:
                    raise ValueError("Сначала импортируйте сцену в этот сеанс.")
                key = (camera.strip(),int(time_ms))
                if not key[0] or key[1]<0:
                    raise ValueError("Укажите имя камеры и время в миллисекундах.")
                cached = self.scene_frames.get(key)
                if cached and cached.is_file() and self.current_copy_matches():
                    with cached.open("rb") as stream:
                        valid = hashlib.file_digest(stream, "sha256").hexdigest()==self.frame_hashes.get(key)
                    if valid:
                        self.scene_frames.move_to_end(key)
                        return cached
                result = self.post("/render/capture", {"camera":key[0],"time_ms":key[1]})
                artifact = result.get("artifact",{})
                target = Path(artifact.get("path",""))
                if not result.get("requestedCutsceneFrameVerified") or not target.is_file():
                    raise RuntimeError("Toolkit не подтвердил кадр катсцены")
                with target.open("rb") as stream:
                    if hashlib.file_digest(stream,"sha256").hexdigest() != artifact.get("sha256"):
                        raise RuntimeError("Контрольная сумма кадра не совпадает с отчётом Toolkit")
                self.frame_hashes[key] = artifact["sha256"]
                self.scene_frames[key] = target
                if len(self.scene_frames)>64:
                    old,_ = self.scene_frames.popitem(last=False)
                    self.frame_hashes.pop(old,None)
                return target
            if operation == "prepare":
                return {"pid": self.receipt["pid"], "renderBackend": backend,
                        "document": str(path), "status":"Готов"}
            if operation == "terrain":
                target = self.session / f"view-{time.time_ns()}.png"
                result = self.post("/terrain/capture", {"output":str(target)})
                if not result.get("requestedTerrainFrameVerified") or not target.is_file():
                    raise RuntimeError("Toolkit не подтвердил кадр Terrain")
                return target
            if operation == "data":
                anchor = tuple(row[:2])
                confirmed = local_sdk() and self.current_copy_matches()
                if anchor in self.data_snapshots and confirmed:
                    self.data_snapshots.move_to_end(anchor)
                    return {**self.data_snapshots[anchor], "acceleratorCacheHit":True}
                self.clear_scene()
                request = {"catalog": row[0], "object_id": row[1], "field_limit": 100}
                if not confirmed:
                    request["map"] = str(path)
                result = self.job("read_data", request, 90)
                if "map" not in request:
                    with self.key[0].open("rb") as stream:
                        unchanged = hashlib.file_digest(stream, "sha256").digest() == self.key[1]
                    if not unchanged:
                        return {**result, "status": "FAILED", "sourceUnchanged": False,
                                "error": "Source map changed during inspection", "acceleratorCacheHit": False}
                if (result.get("identityVerified") and result.get("complete") and result.get("sourceUnchanged")
                        and (result.get("catalog"),result.get("objectId")) == anchor):
                    result = {**result,"acceleratorCapturedAt":time.time()}
                    if len(json.dumps(result)) < 1024*1024:
                        self.data_snapshots[anchor] = result
                        if len(self.data_snapshots) > 16:
                            self.data_snapshots.popitem(last=False)
                return {**result,"acceleratorCacheHit":False}
            if operation == "triggers":
                self.invalidate()
                if not self.current_copy_matches():
                    # A previous conversion may have changed the worker's active document.
                    self.close()
                    self.prepare(path,backend,"Triggers")
                    if not self.current_copy_matches():
                        raise RuntimeError("Невозможно подтвердить копию карты для компиляции.")
                submitted=time.perf_counter()
                locale=compile_locale(*self.key[:2])
                result=self.job("compile_current", {"locale":locale}, 180)
                with self.key[0].open("rb") as stream:
                    original=hashlib.file_digest(stream,"sha256").digest()
                if original!=self.key[1]:
                    self.invalidate()
                    raise RuntimeError("Карта изменилась во время компиляции. Результат устарел.")
                result={**result, "prepareEditorSeconds":submitted-began,
                        "compileJobSeconds":time.perf_counter()-submitted}
                # Keep compiler status independent of generation and Messages.
                steps = result.get("steps")
                compiled = steps.get("compile") if isinstance(steps,dict) else None
                result["verifiedCompilation"] = bool(
                    result.get("status")=="NATIVE_XML_TO_GALAXY_BACKGROUND_PASSED"
                    and result.get("nativeGenerationVerified") is True
                    and result.get("nativeCompilePassed") is True and result.get("compilerErrors")==0
                    and isinstance(compiled,dict) and compiled.get("nativeCompilePassed") is True
                    and compiled.get("compilerErrors")==0)
                return result
            raise ValueError(operation)


def capture(path, backend="vulkan", count=1):
    path = Path(path).resolve(strict=True)
    with worker() as (call, session):
        start = time.monotonic()
        opened = call("/editor/start", {"template": str(path), "render_backend": backend})
        startup = time.monotonic() - start
        frames = []
        for i in range(count):
            frame = session / f"terrain-{i}.png"
            now = time.monotonic()
            result = call("/terrain/capture", {"output": str(frame)})
            if not result.get("requestedTerrainFrameVerified") or not frame.is_file():
                raise RuntimeError("Toolkit не вернул кадр Terrain")
            frames.append({"seconds": time.monotonic()-now, "path": str(frame), "native": result})
        report = {"backendRequested": backend, "startupSeconds": startup, "startup": opened, "frames": frames}
        (session/"capture.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf8")
        return session/"capture.json"


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("map")
    parser.add_argument("--backend", choices=["vulkan", "legacy"], default="vulkan")
    parser.add_argument("--count", type=int, choices=range(1, 21), default=1)
    args = parser.parse_args()
    print(capture(args.map, args.backend, args.count))
