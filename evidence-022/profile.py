"""Read local Hex-Rays and paired addresses, count each ETW stack once per group."""
from pathlib import Path
import argparse
import csv
import sqlite3

# RVA 97563, RVA 98745, independent marker(s) from the saved IDA decompilation
FUNCTIONS = [
    (0x5207F0, 0x51C950, ('sub_7FF743097570(', 'sub_7FF743097620(', 'sub_7FF7430974D0(')),
    (0x1F37570, 0x1F2FCC0, (', 4172,', 'qword_7FF745484D10')),
    (0x1F37620, 0x1F2FD70, (', 4110,', 'a1 + 320')),
    (0x1F374D0, 0x1F2FC20, (', 4110,', 'a1 + 320')),
    (0x1F36040, 0x1F2E790, (', 4140, a2, 2',)),
    (0x1F35B30, 0x1F2E280, (', 4171,', 'qword_7FF745484D10')),
    (0x1F45F90, 0x1F3E6E0, (', 49, 0', 'qword_7FF745484D10')),
    (0x1F44EA0, 0x1F3D5F0, (', 4362, 4', ', 4362, 1')),
    (0x1F41220, 0x1F39970, (', 4414,', '48 * v5')),
]


def check(root):
    def read(name):
        return sqlite3.connect((root / name).resolve().as_uri() + '?mode=ro', uri=True)
    with read('work.db') as ida, read('P1030/whole.db') as match:
        for old, current, markers in FUNCTIONS:
            text, = ida.execute('select raw from result where a=?', (old,)).fetchone()
            target, state = match.execute('select b,state from pairs where a=?', (old,)).fetchone()
            if (target, state) != (current, 'relocations') or not all(s in text for s in markers):
                raise ValueError(f'Unconfirmed function {old:#x}')


def profile(folder, name):
    stacks = [set(int(v, 16) for v in line.split(','))
              for line in (folder / (name + '.rvas')).read_text().splitlines()]
    groups = {
        'set_item': {0x1F2FD5E}, 'rect': {0x1F2FDE2}, 'selected': {0x1F2E7AF},
        'width_read': {0x2C2AB2}, 'width_measure': {0x2C2AF3},
        'tree_next': {0x1F3D676, 0x1F3D6BF}, 'tree_param': {0x1F399CE},
        'tree_free': set(range(0x7106B0, 0x7106C4)) | set(range(0x1F39EE0, 0x1F39EF8)),
        'data_parts': set(range(0x256440, 0x256603)) | set(range(0x2561B0, 0x256229))
                      | set(range(0x24ECF0, 0x24ED66)) | set(range(0x221FB30, 0x221FB64)),
    }
    groups['report_union'] = set.union(*(groups[k] for k in ('set_item', 'rect', 'selected', 'width_read', 'width_measure')))
    groups['tree_union'] = groups['tree_next'] | groups['tree_param'] | groups['tree_free']
    return dict(trace=name, samples=len(stacks), **{
        key: sum(not stack.isdisjoint(group) for stack in stacks) for key, group in groups.items()
    })


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('p994', type=Path)
    parser.add_argument('traces', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    check(args.p994)
    records = [profile(args.traces, name) for name in ('Data2', 'Actors3', 'Models3', 'UI3', 'Triggers4')]
    with args.output.open('w', newline='', encoding='ascii') as out:
        writer = csv.DictWriter(out, fieldnames=records[0], lineterminator='\n')
        writer.writeheader()
        writer.writerows(records)
