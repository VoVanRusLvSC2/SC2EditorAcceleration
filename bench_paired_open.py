"""Run alternating first-open benchmarks in fresh, sequential private editors."""

import argparse
import json
import os
from unittest.mock import patch
from pathlib import Path
import tempfile
from statistics import median

from bench_first_open import ROOT, run
from direct_open import FLAGS


def metrics(pairs, module="Cutscenes"):
    """Require a verified model or a Terrain frame in both runs of each pair."""
    def verified(sample):
        if sample.get("error"):
            return False
        if module == "Terrain":
            return bool(sample.get("verifiedPngBytes"))
        return bool(sample.get("action", {}).get("sceneItem") and
                    "firstModelAdded" in sample.get("marks", {}))
    modes = ("standardLayout", "acceleratedLayout")
    complete = [
        pair for pair in pairs
        if all(verified(pair.get(mode, {})) for mode in modes)
    ]
    result = {"completeFramePairs" if module == "Terrain" else "completeActionPairs": len(complete)}
    for mark in ("window", "firstPresent", "responsive", "firstModelAdded"):
        matched = [p for p in complete if all(mark in p[m]["marks"] for m in modes)]
        if matched:
            before, after = (median(p[m]["marks"][mark] for p in matched) for m in modes)
            result[mark] = {"pairs": len(matched), "standardMedianSeconds": before,
                            "acceleratedMedianSeconds": after,
                            "reductionPercent": 100 * (before - after) / before}
    return result


def paired(document, module, pairs, tag, *, catalog=False):
    folder = ROOT / ".work/cold-profiles"
    folder.mkdir(exist_ok=True, parents=True)
    base = Path(tempfile.mkdtemp(prefix=tag + "-", dir=folder))
    summary = {"map": document.name, "module": module, "pairs": []}
    summary["experiment"] = "catalog" if catalog else "layout"
    try:
        for index in range(pairs):
            pair = {}
            summary["pairs"].append(pair)
            for baseline in [True, False] if index % 2 == 0 else [False, True]:
                mode = "standardLayout" if baseline else "acceleratedLayout"
                label = f"{base.name}-{index + 1}-{mode}"
                options = {}
                if catalog:
                    options["SC2_ACCEL_CATALOG"] = "0" if baseline else "1"
                    options["SC2_CATALOG_LOG"] = str(base / (label + ".txt"))
                try:
                    with (
                        tempfile.TemporaryDirectory(dir=base, prefix="worker-") as work,
                        patch.dict(os.environ, SC2_ACCEL_WORKER_DIR=work, **options),
                    ):
                        run(
                            document,
                            module,
                            label,
                            baseline=baseline and not catalog,
                            add_model=module == "Cutscenes",
                        )
                except (RuntimeError, TimeoutError, OSError) as exc:
                    pair[mode] = {"error": str(exc)}
                finally:
                    result = folder / label / "result.json"
                    if result.exists():
                        value = json.loads(result.read_text("utf8"))
                        pair[mode] = {
                            key: value[key]
                            for key in ("marks", "action", "error", "verifiedPngBytes", "cpuSeconds", "isolation", "otherProcessesBefore", "otherProcessesAfter")
                            if key in value
                        }
                        pair[mode]["report"] = str(result)
                        if catalog and not baseline:
                            log = Path(options["SC2_CATALOG_LOG"])
                            expected = "attached-list" if module == "Cutscenes" else "attached-tree"
                            if not log.is_file() or expected not in log.read_text("utf8"):
                                pair[mode].setdefault("error", "No catalog extension activity confirmed")
                    (base / "pairs.json").write_text(json.dumps(summary, indent=2), "utf8")
    finally:
        if module in ("Cutscenes", "Terrain"):
            summary["comparison"] = metrics(summary["pairs"], module)
        (base / "pairs.json").write_text(json.dumps(summary, indent=2), "utf8")
        print(base / "pairs.json", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("map", type=Path)
    parser.add_argument("module", choices=FLAGS)
    parser.add_argument("--pairs", type=int, default=5)
    parser.add_argument("--catalog", action="store_true", help="Compare native and lazy catalogs with the same layout")
    options = parser.parse_args()
    if options.catalog and options.module not in ("Cutscenes", "Terrain"):
        parser.error("--catalog requires Cutscenes or Terrain")
    if options.pairs < 1:
        parser.error("--pairs must be positive")
    paired(
        options.map.resolve(strict=True), options.module, options.pairs, "paired-open", catalog=options.catalog
    )
