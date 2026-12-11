import argparse
import json
import statistics
import time
from pathlib import Path
from toolkit import WarmEditor
from counters import snapshot


def measure(path, tasks, unit):
    editor = WarmEditor()
    report = {"map":path.name}
    try:
        start = time.perf_counter()
        assert not editor.prepare(path, "vulkan")
        report["coldReadyMs"] = (time.perf_counter()-start)*1000
        report["editorPid"] = editor.receipt["pid"]
        report["backend"] = editor.receipt["renderBackend"]
        report["desktop"] = editor.receipt.get("desktopObservation")
        report["warmReadyMs"] = []
        for _ in range(5):
            start = time.perf_counter()
            assert editor.prepare(path,"vulkan") and editor.receipt["pid"] == report["editorPid"]
            report["warmReadyMs"].append((time.perf_counter()-start)*1000)
        report["warmMedianMs"] = statistics.median(report["warmReadyMs"])
        for task in tasks:
            before = snapshot(editor.receipt["pid"])
            start = time.perf_counter()
            try:
                result = editor.execute(path,"vulkan",task,("Unit",unit))
                if isinstance(result,Path):
                    report[task] = {"verified":True, "pngBytes":result.stat().st_size}
                else:
                    report[task] = {k:v for k,v in result.items() if k in
                                    ("status","outcome","complete","compiled","error","fieldCount","sourceUnchanged","identityVerified","objectId","nativeCompilePassed","compilerErrors","nativeGenerationVerified")}
            except Exception as exc:
                report[task] = {"error":str(exc)[:900]}
            elapsed = time.perf_counter()-start
            report[task]["ms"] = elapsed*1000
            after = snapshot(editor.receipt["pid"])
            if before and after and before["created"] == after["created"]:
                cpu = after["cpuSeconds"]-before["cpuSeconds"]
                report[task].update(editorCpuSeconds=cpu, averageLogicalCores=cpu/elapsed,
                                    peakWorkingSetMiB=after["peakWorkingSetMiB"])
            if task == "data" and report[task].get("complete"):
                start = time.perf_counter()
                again = editor.execute(path,"vulkan","data",("Unit",unit))
                report[task]["repeatReadMs"] = (time.perf_counter()-start)*1000
                report[task]["repeatCacheHit"] = again["acceleratorCacheHit"]
        return report
    finally:
        editor.close()


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("map",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--tasks", choices=("terrain","data","triggers"), nargs="+", default=["terrain","data","triggers"])
    parser.add_argument("--unit", default="Marine")
    args=parser.parse_args()
    args.out.write_text(json.dumps(measure(args.map,args.tasks,args.unit),ensure_ascii=False,indent=2),encoding="utf8")
