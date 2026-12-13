"""Read the bounded, cooperative V11 GUI-thread diagnostics. Only for a newly launched owned job."""

import mmap
import re
import struct
from collections import Counter
from uuid import uuid4

from v11_series import enforce

MAGIC = 0x31504647
VERSION = 1
CAPACITY = 8192
HEADER = struct.Struct("<8I4Q")
TOTAL = struct.Struct("<8Q")
SAMPLE = struct.Struct("<7QiI32s")
BUCKETS = (
    "other",
    "first_tree",
    "repeat_tree",
    "tree_count",
    "tree_change",
    "list",
    "measure",
    "external_count",
    "lifecycle",
)
OFFSET = HEADER.size + TOTAL.size * len(BUCKETS)
SIZE = OFFSET + CAPACITY * SAMPLE.size
HEADER_FIELDS = (MAGIC, VERSION, CAPACITY, SAMPLE.size)
TAG = re.compile(r"[a-z][a-z0-9-]{0,30}\Z")


def normalize(value, hz):
    return value * 1_000_000_000 // hz


class Page:
    """Only numeric payloads and constant event names are defined by the extension."""

    def __init__(self):
        self.name = "Local\\SC2V11-Stats-" + uuid4().hex
        self.buffer = mmap.mmap(-1, SIZE, tagname=self.name, access=mmap.ACCESS_WRITE)
        enforce(not any(self.buffer[: HEADER.size]), "Diagnostic name already used")
        HEADER.pack_into(self.buffer, 0, *HEADER_FIELDS, *([0] * 8))

    def __enter__(self):
        return self

    def close(self):
        self.buffer.close()

    def __exit__(self, *args):
        self.close()

    def header(self, pid, tid):
        fields = HEADER.unpack_from(self.buffer)
        enforce(fields[:4] == HEADER_FIELDS, "Profile layout differs")
        owner, thread, n, lost, hz, opened, calls, depth = fields[4:]
        enforce((pid, tid) == (owner, thread) and min(pid, tid) > 0, "Wrong diagnostic writer")
        enforce(n <= CAPACITY and hz and opened, "Incomplete diagnostic header")
        return n, lost, hz, opened, calls, depth

    def records(self, pid, tid):
        n, lost, hz, opened, calls, depth = self.header(pid, tid)
        for i in range(n):
            t, interval, own, hwnd, num, detail, system, control, level, raw = SAMPLE.unpack_from(
                self.buffer, OFFSET + SAMPLE.size * i
            )
            tag = raw.partition(b"\0")[0].decode("ascii")
            enforce(
                TAG.fullmatch(tag) and opened <= t and own <= interval and level <= depth,
                "Invalid diagnostic record",
            )
            yield t, interval, own, hwnd, num, detail, system, control, level, tag

    def logs(self, pid, tid):
        """Private compatibility input to the existing V10 receipt checker. Never exported."""
        return [
            f"{ms} {h:016X} {control} {tag} {n} {detail} pid={pid} tid={tid}"
            for _, _, _, h, n, detail, ms, control, _, tag in self.records(pid, tid)
        ]

    def snapshot(self, pid, tid, origin, targets=None, *, finished=True):
        count, lost, hz, opened, calls, depth = self.header(pid, tid)
        totals = {}
        for i, bucket in enumerate(BUCKETS):
            num, spent, own, longest, first, last, end, nested = TOTAL.unpack_from(
                self.buffer, HEADER.size + TOTAL.size * i
            )
            if not num:
                continue
            if finished:
                enforce(
                    own <= spent
                    and longest <= spent
                    and nested <= num
                    and opened <= first <= last <= end,
                    "Inconsistent aggregate",
                )
            totals[bucket] = dict(
                calls=num,
                inclusive_ns=normalize(spent, hz),
                own_ns=normalize(own, hz),
                longest_ns=normalize(longest, hz),
                first_ns=normalize(first, hz) - origin,
                last_ns=normalize(last, hz) - origin,
                end_ns=normalize(end, hz) - origin,
                nested=nested,
            )
        if finished:
            enforce(sum(x["calls"] for x in totals.values()) == calls, "Unfinished callback")
        rows = []
        ids = {}
        serial = 0
        for t, interval, own, h, n, detail, ms, control, level, tag in self.records(pid, tid):
            if h and h not in ids:
                serial += 1
                ids[h] = serial
            module = (targets or {}).get(h)
            if tag in ("fallback", "release-worker-cycles"):
                detail = 0
            rows.append(
                dict(
                    at_ns=normalize(t, hz) - origin,
                    elapsed_ns=normalize(interval, hz),
                    own_ns=normalize(own, hz),
                    instance=ids.get(h, 0),
                    count=n,
                    detail=detail,
                    control_id=control,
                    level=level,
                    tag=tag,
                    target=module,
                )
            )
            if tag in ("tree-destroy", "tree-end", "width-end", "discard"):
                ids.pop(h, None)
        return dict(
            open_ns=normalize(opened, hz) - origin,
            frequency=hz,
            capacity=CAPACITY,
            records=count,
            dropped=lost,
            calls=calls,
            deepest=depth,
            finished=finished,
            buckets=totals,
            counts=dict(Counter(row["tag"] for row in rows)),
            events=rows,
        )
