import argparse
import json
import os
from pathlib import Path
import threading
import time
from unittest.mock import patch

from model_catalog import batches
from model_picker import searchable
from native import SearchIndex
from toolkit import WarmEditor
from bench_load import process_load


def measure(document, phase, workers, cache):
    record = {"map": document.name, "indexPhase": phase, "workers": workers}
    stop = threading.Event()
    ready = threading.Event()
    started = time.perf_counter()

    def index():
        try:
            for rows in batches(document):
                if stop.is_set():
                    return
                if rows:
                    index = SearchIndex([searchable(row) for row in rows])
                    if not ready.is_set() and any(index.find(["marine"], workers)):
                        record["marineFromStart"] = time.perf_counter() - started
                        ready.set()
            record["indexComplete"] = time.perf_counter() - started
            if not ready.is_set():
                record["indexError"] = "Marine missing"
        except Exception as exc:
            record["indexError"] = str(exc)
        finally:
            ready.set()

    task = threading.Thread(target=index)
    editor = WarmEditor()
    with patch("model_catalog.CACHE", cache), patch("native.WORKERS", workers):
        try:
            record["otherProcessesBefore"] = process_load(None)
            started = time.perf_counter()
            if phase == "early":
                task.start()
            editor.prepare(document, "vulkan", "Terrain")
            record["workerReady"] = time.perf_counter() - started
            png = editor.execute(document, "vulkan", "terrain")
            record["verifiedTerrainFromStart"] = time.perf_counter() - started
            record["pngBytes"] = png.stat().st_size
            if phase == "afterVerifiedFrame":
                task.start()
            ready.wait(30)
            record["otherProcessesAfter"] = process_load(editor.receipt["pid"])
            return record
        finally:
            stop.set()
            if task.ident is not None:
                task.join()
            editor.close()


if __name__ == "__main__":
    import tempfile

    parser = argparse.ArgumentParser(
        description="Compare index scheduling during private editor startup."
    )
    parser.add_argument("map", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    for n in (4, 8, 16):
        for phase in (
            ("early", "afterVerifiedFrame")
            if n != 8
            else ("afterVerifiedFrame", "early")
        ):
            with (
                tempfile.TemporaryDirectory(dir=args.out) as temp,
                patch.dict(os.environ, SC2_ACCEL_WORKER_DIR=temp),
            ):
                result = measure(
                    args.map.resolve(strict=True), phase, n, Path(temp) / "index-cache"
                )
                (args.out / f"{phase}-{n}.json").write_text(
                    json.dumps(result, indent=2), "utf8"
                )
