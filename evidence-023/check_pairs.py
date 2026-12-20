"""Read the saved IDA and relocations tables in place, without changing either."""
from pathlib import Path
import sqlite3
import sys

root = Path(sys.argv[1])
def read(name):
    return sqlite3.connect((root / name).resolve().as_uri() + '?mode=ro', uri=True)

pairs = [
    (0x3FCE60, 0x3F8FF0, ['sub_7FF74178FEB0(', 'a1 + 864'] +
     [f', {i}, *(_QWORD *)(a1 + 896)' for i in (22,23,24)]),
    (0x62FEB0, 0x62BFE0, ['a1 + 3672', 'a1 + 3664', 'a6 | 0x880000']),
    (0x51DF80, 0x51A0E0, ['v8 + 368', '*a1 + 368', 'sub_7FF74144A520']),
    (0x5207F0, 0x51C950, ['sub_7FF743097570(', 'sub_7FF743097620(']),
    (0x1F37570, 0x1F2FCC0, [', 4172,', 'qword_7FF745484D10']),
    (0x1F45F90, 0x1F3E6E0, [', 49, 0', 'qword_7FF745484D10']),
    (0x1F371A0, 0x1F2F8F0, ['v10[0] = 4;', ', 4192,']),
    (0x1F41220, 0x1F39970, [', 4414,', '48 * v5']),
]
with read('work.db') as ida, read('P1030/whole.db') as match:
    for old,new,markers in pairs:
        body, = ida.execute('select raw from result where a=?',(old,)).fetchone()
        target,state = match.execute('select b,state from pairs where a=?',(old,)).fetchone()
        if (target,state)!=(new,'relocations') or not all(m in body for m in markers):
            raise ValueError(hex(old))
        if old==0x3FCE60 and body.count(markers[0])!=3:
            raise ValueError('constructor count')
        print(f'{old:08X} -> {new:08X} {state} OK')
