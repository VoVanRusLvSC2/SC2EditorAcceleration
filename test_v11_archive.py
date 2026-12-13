"""Read all local MPQ entries from temporary copies and compare both manifest paths."""

import argparse
import json
import shutil
import tempfile
from pathlib import Path

import archive
import archive_manifest
import core
import native
from bench_visible import digest
from v11_series import enforce, exclusive, stamp

PROJECT = Path(__file__).resolve().parent
MAPS = ("DustlineJunction.SC2Map", "DangerZone.SC2Map", "NightfallEvacuation.SC2Map")


def verify(source, folder, inspector):
    original = digest(source)
    copy = folder / "Проверка чтения.SC2Map"
    shutil.copy2(source, copy)
    entries = archive_manifest.names(copy)
    fast = archive_manifest.names(copy, native.lib.EnumerateMapNames)
    enforce(entries == fast and len(entries) == len(set(entries)), "Enumeration disagreement")
    if inspector:
        data = json.loads(core.run([core.ARCHIVE, "inspect", copy]))
        external = [
            r["localPath"] for r in data["entries"] if not r["internal"] and r["locale"] == 0
        ]
        enforce(
            sorted(s.lower() for s in external) == sorted(s.lower() for s in entries),
            "Inspector disagreement",
        )
    with archive.opened(copy) as handle:
        total = sum(len(archive.read_open(handle, e)) for e in entries)
    enforce(total > 0 and archive.read_entry(copy, "DocumentInfo"), "Unreadable document")
    enforce(digest(copy) == original == digest(source), "Map changed")
    return dict(
        name=source.name,
        sha256=original,
        unchanged=True,
        entries=len(entries),
        bytesRead=total,
        nativeMatches=True,
        inspectorMatches=True if inspector else None,
    )


def check_copies(directory, inspector):
    lab = PROJECT / ".work"
    lab.mkdir(exist_ok=True)
    lib = Path(archive.library()._name)
    with tempfile.TemporaryDirectory(dir=lab) as tmp:
        rows = [verify(directory / name, Path(tmp), inspector) for name in MAPS]
    return dict(
        at=stamp(),
        archiveSHA=digest(lib),
        nativeSHA=digest(native.DLL),
        inspectorSHA=digest(core.ARCHIVE) if inspector else None,
        copies=rows,
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("directory", type=Path)
    p.add_argument("--inspector", action="store_true")
    p.add_argument("--save", type=Path)
    args = p.parse_args()
    result = check_copies(args.directory, args.inspector)
    if args.save:
        exclusive(args.save, result)
    print(json.dumps(result, indent=2))
