"""Measure time to the first model search result and completion on a saved document."""

import argparse
import json
import tempfile
import time
from pathlib import Path
from unittest.mock import patch

import model_catalog
from model_picker import searchable
from native import SearchIndex

ROOT = Path(__file__).resolve().parent


def measure(document, query, cache):
    start = time.perf_counter()
    first_batch = first_match = None
    count = 0
    with patch.object(model_catalog, "CACHE", cache):
        for rows in model_catalog.batches(document):
            if not rows:
                continue
            index = SearchIndex([searchable(row) for row in rows])
            if first_batch is None:
                first_batch = time.perf_counter() - start
            if first_match is None and any(index.find(query)):
                first_match = time.perf_counter() - start
            count += len(rows)
    return dict(
        firstBatch=first_batch,
        firstMatch=first_match,
        complete=time.perf_counter() - start,
        rows=count,
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("map", type=Path)
    parser.add_argument("--query", default="marine")
    parser.add_argument("--pairs", type=int, default=3)
    args = parser.parse_args()
    if args.pairs < 1:
        parser.error("--pairs must be positive")
    temp = ROOT / ".work/temp"
    temp.mkdir(parents=True, exist_ok=True)
    terms = args.query.casefold().replace("\\", "/").split()
    runs = []
    for _ in range(args.pairs):
        with tempfile.TemporaryDirectory(dir=temp) as cache:
            runs.append(
                {
                    mode: measure(args.map.resolve(strict=True), terms, Path(cache))
                    for mode in ("cold", "cached")
                }
            )
    print(json.dumps(dict(map=str(args.map), query=args.query, runs=runs), indent=2))
