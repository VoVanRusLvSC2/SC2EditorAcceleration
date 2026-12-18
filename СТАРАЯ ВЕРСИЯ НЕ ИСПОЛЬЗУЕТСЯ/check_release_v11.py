"""Verify a freshly unpacked V11 runtime without launching Galaxy Editor."""

import argparse
import ctypes
import json
import os
import subprocess as sp
import sys
import tempfile
from pathlib import Path

import check_release_v10 as base
import test_v11_launchers
from package_v11 import MODULES, NAME, RUNTIME, sha
from v11_series import enforce, exclusive, stamp


def check(root, output):
    enforce(__debug__ and sys.maxsize > 2**32, "Run x64 without -O")
    binaries = (*base.BINARY.values(), base.SC2, base.CAT)
    result = dict(start=stamp(), manifest=base.manifest(root), binaries={}, rejected=[])
    enforce(result["manifest"] == len(RUNTIME) + len(MODULES) + 2, "Unexpected package size")
    for name in binaries:
        path = root / name
        enforce(base.version(path) == "11.0.0.0", "Unexpected package version")
        result["binaries"][path.name] = base.digest(path)
    lib = ctypes.CDLL(str(root / base.SC2))
    catalog = ctypes.WinDLL(str(root / base.CAT))
    for name in base.API:
        enforce(getattr(lib, name), "Missing CPU export")
    for name in ("EditorCatalogCreated", "EditorCatalogMessage"):
        enforce(getattr(catalog, name), "Missing observer")
    result["cpuExports"] = len(base.API)
    env = {
        k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "VIRTUAL_ENV", "PYTHON"))
    }
    runtime = root / ".venv/Scripts/python.exe"
    code = """import sys,json,archive,ctypes,os
from pathlib import Path
import editor_start,panel,model_picker,picker_windows,core,native,archive_manifest
assert sys.version_info[:2]==(3,13) and sys.maxsize>2**32
assert Path(archive.library()._name).samefile(Path("bin/StormLib.dll"))
assert Path(native.DLL).samefile(Path("bin/SC2EditorAccelerator.dll"))
print(json.dumps(dict(python=sys.version.split()[0],storm=True,imports=True)))"""
    result["isolated"] = json.loads(
        sp.check_output([runtime, "-B", "-X", "utf8", "-c", code], cwd=root, env=env, timeout=60)
    )
    call = [sys.executable, "-B", "-X", "utf8", str(Path(base.__file__).resolve())]
    with tempfile.TemporaryDirectory() as path:
        scratch = Path(path).resolve()
        for label, host in [
            ("missing", None),
            ("other", str(scratch / "other.exe")),
            ("python", sys.executable),
        ]:
            log = scratch / (label + ".log")
            current = dict(env, SC2_CATALOG_LOG=str(log))
            if host:
                current["SC2_ACCEL_CATALOG_HOST"] = host
            sp.run(call + ["--probe", str(root)], env=current, timeout=30, check=True)
            lines = log.read_text("ascii").splitlines()
            enforce(len(lines) == 1 and " host-rejected " in lines[0], "Bad host guard")
            result["rejected"].append(label)
        result["cpu"] = json.loads(
            sp.check_output(call + ["--compare", str(root)], env=env, timeout=90)
        )
        result["launch"] = test_v11_launchers.verify(scratch / "Launch V11", root)
    result["stormSHA"] = base.digest(root / "bin/StormLib.dll")
    result["end"] = stamp()
    if (root.parent / NAME).exists():
        result["zipSHA"] = sha((root.parent / NAME).read_bytes())
    exclusive(output, result)
    print(
        "Verified",
        result["manifest"],
        "files,",
        len(result["launch"]["tests"]),
        "launch cases,",
        result["cpu"]["queries"],
        "queries,",
        len(result["rejected"]),
        "rejected hosts",
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path)
    p.add_argument("output", type=Path)
    args = p.parse_args()
    check(args.root.resolve(strict=True), args.output)
