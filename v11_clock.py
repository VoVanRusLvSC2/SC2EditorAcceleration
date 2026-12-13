"""Anchor catalog GetTickCount64 samples near QPC marks. Never infer precise QPC from tick values."""

import argparse
import json
import time
from dataclasses import asdict, dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent


@dataclass(frozen=True)
class Anchor:
    relative_ns: int
    tick_ms: int
    bracket_ns: int

    @classmethod
    def capture(cls, start_ns):
        import ctypes

        clock = ctypes.WinDLL("kernel32").GetTickCount64
        clock.restype = ctypes.c_ulonglong
        clock.argtypes = []
        lower = time.perf_counter_ns()
        stamp = clock()
        upper = time.perf_counter_ns()
        return cls((lower + upper) // 2 - start_ns, stamp, upper - lower)

    def approximate(self, tick_ms):
        if type(tick_ms) is not int or tick_ms < 0:
            raise ValueError("Invalid system tick")
        return self.relative_ns + (tick_ms - self.tick_ms) * 1_000_000


def legacy():
    base = json.loads((ROOT / "evidence-v10/primary/interrupted.json").read_text("utf8"))
    data = json.loads((ROOT / "evidence-v11/v10-clock.json").read_text("utf8"))
    if base["variant"] != "V10" or not base["identityVerified"] or base["clean"]:
        raise ValueError("Wrong baseline")
    events = data["events"]
    if {
        name: sum(e["event"] == name for e in events) for name in set(e["event"] for e in events)
    } != base["receipt"]["catalog"]:
        raise ValueError("Mismatched event counts")
    (label,) = [e for e in events if e["event"] == "label-start"]
    if (label["code"], label["n"]) != (18, 0x1132):
        raise ValueError("Not a UI wide insertion")
    # Old harness sampled duration with perf_counter and endClock with
    # monotonic in the same update. In CPython 3.11 for Windows the latter
    # used GetTickCount64. No bracket was retained by that version.
    left = round(base["duration"] * 1e9)
    end_ms = round(base["endClock"] * 1000)
    anchor = Anchor(left, end_ms, -1)
    ui = base["steps"][1]
    command = ui["at"] - ui["seconds"]
    estimated = anchor.approximate(label["tick_ms"]) / 1e9 - command
    if not 0 < estimated < ui["caption"]:
        raise ValueError("Event outside measured interval")
    return dict(
        scope="single interrupted V10 attempt, approximate tick alignment",
        retained_bracket=False,
        assumption="endClock used GetTickCount64 and no long preemption at exit",
        command_to_label_ms=round(estimated * 1000),
        label_to_eligible_ms=round((ui["caption"] - estimated) * 1000),
        label_to_reply_ms=round((ui["seconds"] - estimated) * 1000),
        anchor=asdict(anchor),
    )


if __name__ == "__main__":
    arg = argparse.ArgumentParser(description=__doc__)
    arg.add_argument("--save", type=Path)
    arg.add_argument("--check", type=Path)
    args = arg.parse_args()
    result = legacy()
    if args.save:
        with args.save.open("x", encoding="utf8", newline="\n") as f:
            json.dump(result, f, indent=2)
            f.write("\n")
    if args.check and json.loads(args.check.read_text("utf8")) != result:
        raise SystemExit("Timing mismatch")
    print(result)
