"""Measure full process-to-window latency using a fresh hidden Vulkan editor for each run."""
import json
import time
from pathlib import Path
from toolkit import WarmEditor
from modules import modules

def measure_switches(path):
    editor = WarmEditor()
    try:
        start = time.perf_counter()
        editor.prepare(path, "vulkan", "Triggers")
        ready = time.perf_counter()
        windows = []
        for module in ("Cutscenes", "Triggers", "Cutscenes"):
            before = time.perf_counter()
            window = modules(editor.session, editor.receipt, module)
            windows.append(dict(seconds=time.perf_counter()-before, window=window))
        return dict(map=path.name, initialSeconds=ready-start, windows=windows,
                    isolation=editor.receipt.get("desktopObservation"))
    finally:
        editor.close()

def compare(path):
    results = []
    for initial in ("Cutscenes","Triggers","Triggers","Cutscenes"):
        editor = WarmEditor()
        try:
            start = time.perf_counter()
            editor.prepare(path,"vulkan",initial)
            first = time.perf_counter()-start
            result = modules(editor.session,editor.receipt,"Cutscenes")
            results.append(dict(initial=initial,nativeReady=editor.receipt.get("readyModule"),initialSeconds=first,
                                cutscenesSeconds=time.perf_counter()-start,window=result,
                                isolation=editor.receipt.get("desktopObservation")))
            print(initial,results[-1]["cutscenesSeconds"],flush=True)
        finally:
            editor.close()
    return results

if __name__=="__main__":
    import argparse
    parser=argparse.ArgumentParser()
    parser.add_argument("map",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--switches",action="store_true")
    args=parser.parse_args()
    benchmark = measure_switches if args.switches else compare
    args.out.write_text(json.dumps(benchmark(args.map),indent=2,ensure_ascii=False),encoding="utf8")
