"""Run local CPU unit tests, excluding device creation and rendering."""
import os
from pathlib import Path
import tempfile
import unittest

def cases(suite):
    for case in suite:
        if isinstance(case,unittest.TestSuite):
            yield from cases(case)
        else:
            yield case

if __name__=="__main__":
    root=Path(__file__).resolve().parent
    os.chdir(root)
    tmp=root/".work/temp"
    tmp.mkdir(exist_ok=True,parents=True)
    tempfile.tempdir=str(tmp)
    os.environ.update(TEMP=str(tmp),TMP=str(tmp),OMP_THREAD_LIMIT="2")
    names=["test_accelerator","test_catalog_launch","test_launch_v7","test_models","test_night",
           "test_performance","test_v5","test_v9","test_warm_windows",
           "test_launch_v10","test_archive_v10","test_manifest_v10","test_frozen_v10","test_queue_v10","test_directory_v10","test_search_v10","test_xml_v10","test_demand_v10","test_branch_v10"]
    collection=unittest.defaultTestLoader.loadTestsFromNames(names)
    suite=unittest.TestSuite(case for case in cases(collection)
        if case.id()!="test_accelerator.Checks.test_heightmap_and_d3d11")
    import json, time, hashlib
    from datetime import datetime, timezone
    def stamp():return datetime.now(timezone.utc).isoformat()
    def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
    log=dict(start=stamp(),tests=[case.id() for case in cases(suite)],sha256={
        p.name:sha(p) for p in (root/"bin").glob("SC2*.dll")})
    assert not any(name.endswith("test_heightmap_and_d3d11") for name in log["tests"])
    start=time.monotonic()
    result=unittest.TextTestRunner().run(suite)
    log.update(end=stamp(),duration=time.monotonic()-start,count=result.testsRun,
               skipped=[test.id() for test,_ in result.skipped],
               failures=[test.id() for test,_ in result.errors+result.failures],
               passed=result.wasSuccessful())
    folder=root/"evidence-v10"
    folder.mkdir(exist_ok=True)
    (folder/"cpu-validation.json").write_text(json.dumps(log,indent=2),"utf8")
    raise SystemExit(0 if result.wasSuccessful() else 1)
