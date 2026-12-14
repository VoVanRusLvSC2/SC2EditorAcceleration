"""Assemble the Windows V16 binary ZIP from an explicit runtime allowlist."""

import argparse
import ast
import hashlib
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
MODULES = """load16 data16 compare_windows compare13 session_summary session13 first_open opening_io opening_identity archive archive_identity archive_manifest casc catalog_launch component_json
component_queue core counters cutscene_layout direct_open document_index editor_start
frozen_components gc_phase launch_cache model_catalog model_picker modules native
open_cpu opening_burst panel picker_windows project_paths source_manifest tk_rows
toolkit ui_delivery warm_windows workload""".split()
RUNTIME = (
    "SC2 Editor Acceleration.exe",
    "SC2 Editor Warm Start.exe",
    "SC2EditorAccelerator.exe",
    "bin/SC2EditorCatalog.dll",
    "bin/SC2EditorAccelerator.dll",
    "model.mjs",
    "setup-v16.cmd",
    "requirements.txt",
    "INSTALL_V16_EN.md",
    "V16_RU.md",
    "SC2 First Open.cmd",
    "Compare Original vs V16.cmd",
    "Compare All Windows.cmd",
    "Compare Cutscenes.cmd",
    "Compare Data.cmd",
    "SC2 Editor Accelerator.cmd",
    "third_party/SC2EditorToolkit/NOTICE",
    "third_party/SC2EditorToolkit/LICENSE",
    "third_party/SC2EditorToolkit/THIRD_PARTY.txt",
)
NAME = "SC2-Editor-Acceleration-V16-x64.zip"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def assemble(dest, storm):
    files = {f: ROOT / f for f in RUNTIME}
    for module in MODULES:
        path = ROOT / (module + ".py")
        files[path.name] = path
        for t in ast.walk(ast.parse(path.read_text("utf-8-sig"))):
            if isinstance(t, ast.Import):
                deps = [a.name for a in t.names]
            elif isinstance(t, ast.ImportFrom):
                deps = [t.module or ""]
            else:
                continue
            for name in deps:
                base = name.split(".")[0]
                if (ROOT / (base + ".py")).is_file() and base not in MODULES:
                    raise RuntimeError("Missing import " + base)
    files["bin/StormLib.dll"] = storm / "StormLib.dll"
    files["third_party/StormLib/LICENSE"] = storm / "LICENSE"
    dest.mkdir(parents=True, exist_ok=True)
    data = {n: p.read_bytes() for n, p in sorted(files.items())}
    listing = "".join(f"{sha(b)}  {n}\n" for n, b in data.items())
    data["SHA256SUMS.txt"] = listing.encode("utf8")
    target = dest / NAME
    with zipfile.ZipFile(target, "x", compression=zipfile.ZIP_DEFLATED) as out:
        for name, value in data.items():
            hdr = zipfile.ZipInfo(name)
            hdr.compress_type = zipfile.ZIP_DEFLATED
            hdr.external_attr = 0o100644 << 16
            out.writestr(hdr, value)
    with zipfile.ZipFile(target) as source:
        if source.namelist() != list(data) or any(source.read(k) != v for k, v in data.items()):
            raise RuntimeError("Invalid archive")
    line = sha(target.read_bytes()) + "  " + NAME + "\n"
    with (dest / (NAME + ".sha256")).open("x", encoding="ascii", newline="\n") as f:
        f.write(line)
    print(len(data), "entries", line.strip())


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("dest", type=Path)
    p.add_argument("storm", type=Path, help="Directory with Unicode x64 StormLib.dll and LICENSE")
    args = p.parse_args()
    assemble(args.dest, args.storm)
