"""Optional diagnostic, not part of scored pairs. ETL remains local."""
from contextlib import contextmanager
import os
from pathlib import Path
import shutil
import subprocess
from uuid import uuid4


@contextmanager
def profile(folder,enabled):
    if not enabled:
        yield
        return
    wpr=shutil.which("wpr")
    xperf=shutil.which("xperf")
    if not wpr or not xperf:
        raise RuntimeError("WPR and xperf required")
    target=Path(folder).resolve()
    target.mkdir(parents=True,exist_ok=True)
    name="SC2Accel17-"+uuid4().hex
    etl=target/(name+".etl")
    def call(*args):
        return subprocess.run([wpr,*args,"-instancename",name],check=True,
                              creationflags=subprocess.CREATE_NO_WINDOW)
    call("-start","CPU","-start","DiskIO")
    try:
        yield
    finally:
        try:
            call("-stop",str(etl))
        except subprocess.CalledProcessError:
            call("-cancel")
            raise
        with etl.with_suffix(".stats.txt").open("wb") as stream:
            subprocess.run([xperf,"-i",etl,"-a","tracestats"],stdout=stream,
                           creationflags=subprocess.CREATE_NO_WINDOW,check=True)
