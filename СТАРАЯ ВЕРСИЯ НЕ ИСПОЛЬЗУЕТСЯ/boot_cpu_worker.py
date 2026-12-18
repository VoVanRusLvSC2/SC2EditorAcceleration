"""CPU-only launch stages on copies. Never calls start_editor, Popen or Tk."""
import sys
import time

entry=time.perf_counter()
def elapsed():return (time.perf_counter()-entry)*1000

def main(folder,filename,variant):
    sys.path.insert(0,folder)
    from pathlib import Path
    import threading
    import os
    from catalog_launch import compatibility
    from direct_open import command
    from launch_cache import prime
    doc=Path(filename)
    assert doc.is_file()
    exe=Path(command(doc,"Text")[0])
    config=elapsed()
    errors=[]
    ready=[]
    worker=None
    def load():
        try:
            if variant=="modules":
                import native
                import model_catalog
            elif variant=="reader":
                import core
                import archive
                import archive_manifest
                archive.library()
            elif variant=="dependencies":
                import win32process,win32api
                import core, native, model_catalog
                import opening_burst
            elif variant=="full":
                import win32process,win32api
                import core,native,model_catalog,archive,archive_manifest,opening_burst
                archive.library()
        except BaseException as e:
            errors.append(type(e).__name__)
        ready.append(elapsed())
    scheduled=elapsed()
    task=prime(doc)
    read_requested=elapsed()
    if variant in ("modules","dependencies","reader","full"):
        worker=threading.Thread(target=load,daemon=True)
        worker.start()
    if variant not in ("dependencies","full","late-win32"):
        import win32process
    verify_start=elapsed()
    assert compatibility(exe)=="compatible"
    verified=elapsed()
    import win32process,win32api
    can_create=elapsed()
    # Actual editor creation is intentionally absent. Do not initialize UI.
    if worker:
        worker.join(timeout=30)
        assert not worker.is_alive() and not errors
    import opening_burst
    import model_picker
    import model_catalog
    import native
    import hashlib,json
    assert Path(model_picker.__file__).resolve().parent==Path(folder)
    imported=elapsed()
    def no_reader(*args,**kwargs):
        raise AssertionError("This trial must use only previously copied dependency rows")
    model_catalog.casc_reader=no_reader
    docs=[]
    blocks=[]
    first=None
    local=None
    masks=[]
    watch={}
    for rows in model_catalog.batches(doc,installed=False,watched=watch):
        if local is None:local=elapsed()
        if not rows:continue
        pool=native.SearchIndex([model_picker.searchable(row) for row in rows])
        hits=pool.find(["m3"])
        if first is None and hits.find(1)>=0:first=elapsed()
        masks.append(bytes(hits))
        docs.extend(rows)
        blocks.append(len(rows))
    completed=elapsed()
    stamp,key=task.result(timeout=30)
    assert key and stamp and model_catalog.current_sources(watch) and first is not None
    assert b"".join(masks)==bytes("m3" in model_picker.searchable(r) for r in docs)
    print(json.dumps(dict(command=config,prime_request=read_requested-scheduled,
                          verify_start=verify_start,verified=verified,can_create=can_create,
                          preloaded=ready[0] if ready else None,picker=imported,local=local,
                          first=first,ready=completed,count=len(docs),blocks="|".join(map(str,blocks)),
                          key=key,result=hashlib.sha256(json.dumps(docs,ensure_ascii=False).encode()).hexdigest())),
          flush=True)

if __name__=="__main__":
    main(*sys.argv[1:])
