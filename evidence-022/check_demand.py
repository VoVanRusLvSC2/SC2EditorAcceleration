"""Check the identified report transitions offline in the two saved builds."""
import argparse
import hashlib
from pathlib import Path
import sqlite3
import struct

parser = argparse.ArgumentParser()
parser.add_argument("p994", type=Path)
parser.add_argument("text98745", type=Path)
args = parser.parse_args()
text = args.text98745.read_bytes()
if hashlib.sha256(text).hexdigest() != "c5c18718c7ba048897203fbd45ad72f8aff73c40c362607e9c2a1b301c06fd0a":
    raise ValueError("Wrong saved section")

def check(site, target, opcode=0xe8):
    offset = site - 4096
    if text[offset] != opcode or site + 5 + struct.unpack_from("<i", text, offset + 1)[0] != target:
        raise ValueError(hex(site))

def db(file):
    return sqlite3.connect((args.p994 / file).resolve().as_uri() + "?mode=ro", uri=True)

with db("work.db") as ida, db("P1030/whole.db") as pairs:
    for old, new, markers in [
        (0x63e770, 0x63a8a0, ["sub_7FF74179E3A0", "sub_7FF7416805D0"]),
        (0x63e3a0, 0x63a4d0, ["sub_7FF74167FAC0", "sub_7FF74167F9A0"]),
        (0x51f9a0, 0x51bb00, ["sub_7FF7430971A0"]),
        (0x1f371a0, 0x1f2f8f0, ["v10[0] = 4;", ", 4192,"]),
        (0x1f376b0, 0x1f2fe00, [", 4124,", ", 4193,"]),
        (0x1f377a0, 0x1f2fef0, [", 4100,", ", 4143,", ", 4173,", "return result;"]),
    ]:
        body, = ida.execute("select raw from result where a=?", (old,)).fetchone()
        target, state = pairs.execute("select b,state from pairs where a=?", (old,)).fetchone()
        if target != new or state != "relocations" or not all(m in body for m in markers):
            raise ValueError(hex(old))

check(0x63a8b4, 0x63a4d0)
check(0x63a6a0, 0x51bc20)
check(0x51bc43, 0x1f2fe00)
check(0x63a768, 0x51bb00)
check(0x63a829, 0x51bb00)
check(0x51bb52, 0x1f2f8f0)
check(0x63a8c3, 0x51c730)
check(0x51c730, 0x51c950, 0xe9)
check(0x51ca63, 0x1f2fef0)
title = text[0x1f2f8f0-4096:0x1f2f8f0-4096+160]
if bytes.fromhex("c744242004000000") not in title or bytes.fromhex("ba60100000") not in title:
    raise ValueError("Unconfirmed LVCF_TEXT or LVM_SETCOLUMNW")
print("6 Hex-Rays pairs, 9 transfer sites, 98745 header mask and message OK")
