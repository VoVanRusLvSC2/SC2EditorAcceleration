"""One isolated Toolkit pair. Report observed results, never a release gate."""
import csv
import hashlib
from pathlib import Path
import sys

root = Path(sys.argv[1])
priority = ['Data', 'Actors', 'Models', 'UI', 'Triggers']


def read(arm):
    path = root / arm
    with (path / 'session.csv').open(encoding='utf-8-sig') as f:
        meta = {r[0]: r[1] for r in csv.reader(f) if len(r) == 2}
    with (path / 'walk.csv').open(encoding='utf-8-sig') as f:
        rows = list(csv.DictReader(f))
    if hashlib.sha256((path / 'Seed.SC2Map').read_bytes()).hexdigest() != meta['map_sha256']:
        raise ValueError('Changed map')
    if len(set(r['action'] for r in rows)) != len(rows):
        raise ValueError('Repeated action')
    print(arm, meta.get('complete'), meta.get('error', ''), rows[-1]['elapsed_s'])
    return meta, {r['action']: r for r in rows}


a, x = read('original')
b, y = read('candidate')
if any(a[k] != b[k] for k in ('editor_sha256', 'runner_sha256', 'map_sha256')):
    raise ValueError('Different inputs')
if a['workers'] != '0' or b['workers'] != '8' or not {'tree22','pack22'} <= set(b['features'].split()):
    raise ValueError('Unexpected mode')
with (root / 'candidate' / 'events.csv').open() as f:
    events = list(csv.reader(f))
if any('mismatch' in r[1] or 'failure' in r[1] or r[1] in ('tree22-fallback','grid22-fallback') for r in events):
    print('WARNING: mismatch or fallback in DLL marks')


def counters(row):
    # The timestamp is the emission time. A mark outside an action
    # cannot prove use inside the action.
    lo, hi = int(row['begin_tick']), int(row['end_tick'])
    marks = [r for r in events if lo <= int(r[0]) <= hi]

    def count(event, pos=2):
        return sum(int(r[pos]) for r in marks if r[1] == event)

    return [count('grid22-workers'), count('grid22-workers', 3),
            count('grid22-used'), count('grid22-validated'), count('grid22-reads'),
            count('grid22-same'), count('layout21-pages'), count('layout21-pages', 3),
            count('layout18-index'), count('trigger19-labels')]


def metrics(keys):
    times = [sum(float(table[k]['seconds']) for k in keys) for table in (x,y)]
    result = [round(t, 4) for t in times] + [round(100*(times[1]/times[0]-1), 2)]
    for kind in ('editor', 'busy'):
        for data in (a,b):
            def ticks(metric):
                return sum(int(data[metric+'_ticks_'+k]) for k in keys)
            result.append(round(100*ticks(kind)/ticks('system'), 2) if 'Text' not in keys else '')
    return result


common = [k for k in x if k in y]
if common != [k for k in y if k in x]:
    raise ValueError('Different action order')
print('Unpaired', set(x) ^ set(y))
with (root / 'comparison.csv').open('w', newline='') as f:
    w = csv.writer(f)
    w.writerow('action original_s candidate_s delta_pct editor_A editor_B system_A system_B match load_ok used offered packed advisory reads skipped ui_pages ui_offered indexed local_trigger'.split())
    for k in common:
        match = all(x[k][field] == y[k][field] for field in ('proof','sample_sha256','rows','panel','expanded'))
        load = all(r[k]['load_ok']=='1' for r in (x,y))
        row = [k,*metrics([k]),int(match),int(load),*counters(y[k])]
        w.writerow(row)
        print(*row)
    for name, keys in [('priority', priority), ('after_start', common[1:]), ('including_start',common)]:
        if keys and all(k in common for k in keys):
            row = [name,*metrics(keys)]
            w.writerow(row)
            print(*row)
