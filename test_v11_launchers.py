"""Copy only three V13 launchers into a new private folder with stand-in scripts. Never start the editor."""

import argparse
import json
import os
import shutil
import subprocess as sp
import sys
import time
from pathlib import Path
from uuid import uuid4

from bench_visible import digest, version
from v11_series import enforce, exclusive

ROOT = Path(__file__).resolve().parent
SCRIPT = """import sys,json,os
from pathlib import Path
data=dict(script=Path(__file__).name,args=sys.argv[1:],runtime=list(sys.version_info[:3]),
          utf8=sys.flags.utf8_mode,venv=sys.prefix!=sys.base_prefix,clock=bool(os.environ.get("SC2_ACCEL_LAUNCH_TICKS")),
          boost=os.environ.get("SC2_ACCEL_BOOST_OPEN"))
with Path("test.tmp").open("x",encoding="utf8") as f:json.dump(data,f)
Path("test.tmp").replace("observed.json")
"""
CASES = (
    ("SC2 Editor Acceleration.exe","editor_start.py",[],[],None),
    (
        "SC2 Editor Acceleration.exe",
        "editor_start.py",
        ["--module", "Text"],
        ["--module", "Text"],
        None,
    ),
    (
        "SC2 Editor Acceleration.exe",
        "editor_start.py",
        ["--no-boost-open", "--module", "UI"],
        ["--module", "UI"],
        "0",
    ),
    (
        "SC2 Editor Warm Start.exe",
        "editor_start.py",
        ["--module", "Data"],
        ["--warm", "--module", "Data"],
        None,
    ),
    ("SC2EditorAccelerator.exe", "panel.py", [], [], None),
    (
        "SC2EditorAccelerator.exe",
        "direct_open.py",
        ["--module", "Overview Manager"],
        ["--module", "Overview Manager"],
        None,
    ),
)


def verify(base, source):
    base.mkdir(exist_ok=False, parents=True)
    for name in {row[1] for row in CASES}:
        (base / name).write_text(SCRIPT, "utf8")
    files = {}
    for exe in {row[0] for row in CASES}:
        target = base / exe
        shutil.copyfile(source / exe, target)
        enforce(version(target) == "13.1.0.0", "Wrong launcher version")
        files[exe] = digest(target)
    env = {
        k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "PYTHON", "VIRTUAL_ENV"))
    }
    env.update(SC2_ACCEL_LAUNCH_LOG=str(base / "launch.jsonl"))
    data = []
    for use_env in (False, True):
        if use_env:
            sp.run(
                [sys.executable, "-m", "venv", "--without-pip", str(base / ".venv")],
                check=True,
                timeout=40,
                creationflags=sp.CREATE_NO_WINDOW,
            )
        for exe, script, args, expected, boost in CASES:
            name = base / ("Тест с пробелами " + uuid4().hex + ".SC2Map")
            extra = [] if not args else [str(name)]
            record = base / "observed.json"
            enforce(not record.exists(), "Stale test file")
            sp.run(
                [str(base / exe), *args, *extra],
                cwd=base,
                env=env,
                check=True,
                timeout=8,
                creationflags=sp.CREATE_NO_WINDOW,
            )
            deadline = time.monotonic() + 12
            while not record.exists() and time.monotonic() < deadline:
                time.sleep(0.025)
            row = json.loads(record.read_text("utf8"))
            enforce(
                row["runtime"][:2] == [3, 13]
                and row["venv"] == use_env
                and row["utf8"] == 1
                and row["script"] == script
                and row["args"] == expected + extra
                and row["clock"]
                and row["boost"] == boost,
                "Launcher did not deliver the expected parameters",
            )
            row.update(launcher=exe, args=expected, unicode_path=bool(extra))
            record.rename(base / (uuid4().hex + ".json"))
            data.append(row)
    return dict(hashes=files, tests=data)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--source", type=Path, default=ROOT)
    p.add_argument("--save", type=Path)
    opt = p.parse_args()
    result = verify(ROOT / ".work" / ("Тест запуска " + uuid4().hex), opt.source)
    if opt.save:
        exclusive(opt.save, result)
    print("Validated", len(result["tests"]), "launcher cases without an editor")
