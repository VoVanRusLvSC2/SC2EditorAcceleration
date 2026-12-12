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
           "test_performance","test_v5","test_v9","test_warm_windows"]
    collection=unittest.defaultTestLoader.loadTestsFromNames(names)
    suite=unittest.TestSuite(case for case in cases(collection)
        if case.id()!="test_accelerator.Checks.test_heightmap_and_d3d11")
    raise SystemExit(0 if unittest.TextTestRunner().run(suite).wasSuccessful() else 1)
