"""Verify active elapsed time and the list of decisions for each saved checkpoint."""

import argparse
import csv
import hashlib
import json
import zipfile
from datetime import datetime
from pathlib import Path

from v11_series import enforce

ROOT = Path(__file__).resolve().parent
LAB = ROOT / "evidence-v11/checkpoints"


def ledger():
    with (ROOT / "V11_WORKLOG.csv").open("r", encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    seconds = 0
    last = None
    for row in rows:
        a, b = [datetime.fromisoformat(row[k]) for k in ("start_utc", "end_utc")]
        actual = float(row["seconds"])
        enforce(
            a.tzinfo and b.tzinfo and b > a and (not last or last <= a), "Overlapping intervals"
        )
        enforce(abs((b - a).total_seconds() - actual) < 2.0 and actual > 0, "Clock discrepancy")
        proof = (ROOT / row["evidence"]).resolve()
        enforce(proof.is_relative_to(ROOT) and proof.is_file(), "Missing evidence")
        last = b
        seconds += actual
    return seconds


def verify_archive(meta, path):
    with path.open("rb") as f:
        enforce(hashlib.file_digest(f, "sha256").hexdigest() == meta["sha256"], "Archive checksum")
    with zipfile.ZipFile(path) as f:
        enforce(json.loads(f.read("CONTENTS.json")) == meta["files"], "Unexpected snapshot")
        for name, digest in meta["files"].items():
            enforce(hashlib.sha256(f.read(name)).hexdigest() == digest, "Snapshot contents differ")


def report(archives=None):
    text = [
        "# Контрольные точки V11",
        "",
        "Здесь показано только активное время. Продолжительность параллельных задач учитывается один раз. В каждом манифесте указаны SHA‑256 локального снимка и изменённых файлов относительно зафиксированной V10. Рабочие снимки предназначены для восстановления экспериментов, установочная сборка выпускается отдельно.",
        "",
    ]
    last = 0
    checkpoints = sorted(LAB.glob("V11-*.json"))
    for number, file in enumerate(checkpoints, 1):
        m = json.loads(file.read_text("utf8"))
        enforce(
            file.stem == f"V11-{number:02d}"
            and m["archive"] == file.stem + ".zip"
            and m["changed"] == len(m["files"])
            and len(m["sha256"]) == 64,
            "Manifest identity",
        )
        enforce(0 < m["active_seconds"] - last <= 3600, "Checkpoint spacing")
        if archives:
            verify_archive(m, archives / m["archive"])
        when = datetime.fromisoformat(m["at"])
        last = m["active_seconds"]
        h, remainder = divmod(int(last), 3600)
        minutes, seconds = divmod(remainder, 60)
        text.extend(
            [
                f"## [{file.stem}](evidence-v11/checkpoints/{file.name}) · {m['build']}",
                "",
                f"{when:%Y-%m-%d %H:%M:%S} UTC · {h:02d} ч {minutes:02d} мин {seconds:02d} с работы · {m['changed']} файлов",
                "",
            ]
        )
        text.extend("- " + s for s in m["decisions"])
        text.append("")
    return "\n".join(text)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--archives", type=Path)
    p.add_argument("--write", action="store_true")
    args = p.parse_args()
    print("Closed, s", round(ledger(), 3))
    text = report(args.archives)
    dest = ROOT / "V11_CHECKPOINTS_RU.md"
    if args.write:
        dest.write_text(text, "utf8", newline="\n")
    else:
        enforce(dest.read_text("utf8") == text, "Checkpoint list differs")
    print("Verified", dest.name)
