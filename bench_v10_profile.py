"""V9 tracing overhead on isolated Win32 controls. Never starts SC2."""
import csv, ctypes as C, ctypes.wintypes as W, datetime, hashlib, io, json, os
import subprocess as sp
from pathlib import Path
from statistics import median
from time import perf_counter

OUT = Path("evidence-v10")
def utc():
    return datetime.datetime.now(datetime.timezone.utc).isoformat()

class Memory(C.Structure):
    _fields_ = [('cb', W.DWORD), ('faults', W.DWORD)] + [
        (key, C.c_size_t) for key in ('peakRSS', 'rss', 'peakPagePool', 'paged',
                                     'peakUnpaged', 'unpaged', 'pageFile', 'peakCommit', 'private')]

kernel = C.WinDLL("kernel32", use_last_error=True)
def metrics(handle):
    mem = Memory()
    mem.cb = C.sizeof(mem)
    handles = W.DWORD()
    if not kernel.K32GetProcessMemoryInfo(handle, C.byref(mem), W.DWORD(mem.cb)):
        return None
    if not kernel.GetProcessHandleCount(handle, C.byref(handles)):
        return None
    return dict(peakRSS=mem.peakRSS, private=mem.private, peakCommit=mem.peakCommit, handles=handles.value)

def cpu(handle):
    stamps = [C.c_ulonglong() for _ in range(4)]
    if not kernel.GetProcessTimes(handle, *(C.byref(s) for s in stamps)):
        raise C.WinError(C.get_last_error())
    return sum(s.value for s in stamps[2:]) / 10000

def run(args, env, timeout=300):
    start = perf_counter()
    meta = dict(start=utc(), wall_ms=0, peakRSS=0, private=0, peakCommit=0, handles=0)
    with sp.Popen(args, stdout=sp.PIPE, env=env, text=True, encoding="utf-8") as p:
        h = W.HANDLE(int(p._handle))
        while True:
            try:
                output = p.communicate(timeout=0.1)[0]
                break
            except sp.TimeoutExpired:
                if perf_counter() - start > timeout:
                    p.kill()
                    p.communicate()
                    raise TimeoutError(args)
                sample = metrics(h)
                if sample:
                    for key, value in sample.items():
                        meta[key] = max(meta.get(key, 0), value)
        if p.returncode:
            raise sp.CalledProcessError(p.returncode, args)
        meta.update(cpu_ms=cpu(h), wall_ms=(perf_counter()-start)*1000, end=utc())
    return output, meta

def save(file, rows):
    with file.open("w", newline="", encoding="utf-8") as f:
        writer=csv.DictWriter(f, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)

def digest(file):
    return hashlib.sha256(Path(file).read_bytes()).hexdigest()

def main():
    binary = Path(".work/profile9.exe").resolve()
    OUT.mkdir(exist_ok=True)
    ops = 'grids capacity path expand list filter show build sort'.split()
    trials, runs = [], []
    for pair in range(7):
        for slot in range(2):
            trace = slot ^ (pair & 1)
            path = Path(f".work/profile9-{os.getpid()}-{pair}.txt").resolve()
            env = dict(os.environ)
            env.pop("SC2_CATALOG_LOG", None)
            if trace:
                env["SC2_CATALOG_LOG"] = str(path)
            output, runmeta = run([binary, "release", "0", "1"], env)
            rows = list(csv.DictReader(io.StringIO(output)))
            assert len(rows)==36 and {(r['op'], int(r['n'])) for r in rows} == {
                (op, n) for op in ops for n in (1000,5000,20000,50000)}
            for row in rows:
                row.update(pair=pair, arm=trace, slot=slot)
            events = path.read_text().splitlines() if trace else []
            channels = {x.split()[3] for x in events if "-qpc " in x}
            assert bool(channels) == bool(trace)
            runs.append(dict(pair=pair, trace=trace, slot=slot, events=len(events),
                             channels=" ".join(sorted(channels)), exe=digest(binary), **runmeta))
            trials.extend(rows)
            print(pair, trace, len(events), round(runmeta["wall_ms"]), flush=True)
            save(OUT/"profile9-runs.csv", runs)
            save(OUT/"profile9-data.csv", trials)
    stats=[]
    for op in ops:
        for n in (1000,5000,20000,50000):
            ms={(r['pair'],r['arm']):float(r['ms']) for r in trials if r['op']==op and int(r['n'])==n}
            ratios=[ms[i,1]/ms[i,0] for i in range(7)]
            stats.append(dict(op=op, n=n, base_ms=median(ms[i,0] for i in range(7)),
                              trace_ms=median(ms[i,1] for i in range(7)),
                              overhead_pct=round(100*(median(ratios)-1),2),
                              slower=sum(x>1 for x in ratios)))
    save(OUT/"profile9-summary.csv", stats)

if __name__=="__main__":
    main()
