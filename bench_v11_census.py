"""Per-phase API totals inside the private catalog test hosts, never time measurements."""

import os
from argparse import ArgumentParser
from pathlib import Path

from bench_v11_events import ROOT, isolated
from bench_v11_trace import run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

METRICS = "class ancestor title parent id env get_prop set_prop remove_prop style set_style subclass find_sub remove_sub native send count get_text next visible unicode width retry probe delivery created depth external".split()
PHASES = ("create", "early", "fill", "select", "probe", "read", "close")
SCENARIOS = (0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 16, 17, 20, 21, 32, 36, 68, 69)
ARMS = {
    "v9": ("census9", {}),
    "v10": ("census10", {}),
    "local": ("census11", {}),
    "no-label": ("census11", {"SC2_V11_LABELS": "0"}),
    "no-probe": ("census11", {"SC2_V11_NAVIGATION": "0"}),
    "no-ui": ("census11", {"SC2_V11_UI": "0"}),
    "no-trigger": ("census11", {"SC2_V11_TRIGGERS": "0"}),
    "off": ("census11", {"SC2_ACCEL_CATALOG": "0"}),
}


def invoke(name, arm, n):
    stem, flags = ARMS[arm]
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env["SC2_ACCEL_CATALOG"] = "1"
    env.update(flags)
    raw = run_child([str(ROOT / ".work" / (stem + ".exe")), name, str(n)], env, name)
    first, *values = raw.splitlines()
    enforce(int(first.split(",")[-1]) == n, "Count mismatch")
    result = {}
    for line in values:
        scenario, phase, attached, literal, *counters = line.split(",")
        stages = result.setdefault(scenario, {})
        enforce(phase not in stages, "Duplicate phase")
        stages[phase] = dict(
            attached=int(attached),
            literal=int(literal),
            **dict(zip(METRICS, map(int, counters), strict=True)),
        )
    return result


def analyze(records):
    n = records["n"]
    modes = records["arms"]
    enforce(list(modes) == list(ARMS), "Arm mismatch")
    rows = []
    for arm, scenarios in modes.items():
        enforce(list(map(int, scenarios)) == list(SCENARIOS), "Scenario mismatch")
        for key, data in scenarios.items():
            f = int(key)
            m = 2 if f & 4 else 1
            disabled = arm in ("off", "no-probe") or arm == ("no-trigger" if f & 8 else "no-ui")
            enforce(list(data) == list(PHASES), "Phase mismatch")
            birth, early, fill, select, probe, reading, close = data.values()
            enforce(
                early["external"] == (m if f & 16 else 0)
                and probe["external"] == m
                and sum(z["external"] for z in [birth, fill, select, reading, close]) == 0,
                "Unexpected probe",
            )
            enforce(
                probe["attached"] == (0 if disabled else m) and not close["attached"],
                f"Route mismatch {arm} {key}",
            )
            if arm != "v9":
                expected = m if f & 16 and not f & 1 and not disabled else 0
                enforce(
                    early["attached"] == select["attached"] == fill["attached"] == expected,
                    "Passive opening changed",
                )
            if arm == "v10" and not f & 16 and not f & 2:
                checks = n * m if m == 2 and not f & 64 else m
                enforce(
                    fill["count"] == checks and fill["class"] == checks,
                    "Unexpected V10 probe count",
                )
            if arm == "local":
                expected = 0 if f & 2 or early["attached"] else m
                enforce(fill["count"] == expected, "Local initial count")
                enforce(probe["literal"] == (0 if f & 2 else m), "Literal certificate")
            if arm in ("off", "no-label"):
                enforce(not fill["count"], "Observation was not disabled")
            rows.append(
                dict(
                    arm=arm,
                    scenario=f,
                    fill_class=fill["class"],
                    fill_count=fill["count"],
                    delivery=fill["delivery"],
                    native=fill["native"],
                    early=early["attached"],
                    requested=probe["attached"],
                    literal=probe["literal"],
                    title=sum(s["title"] for s in data.values()),
                    ancestor=sum(s["ancestor"] for s in data.values()),
                    checks=sum(s["env"] for s in data.values()),
                    probe=sum(s["probe"] for s in data.values()),
                )
            )
    return rows


def run(args):
    folder = args.folder
    if args.check:
        enforce(
            analyze(read(folder / "raw.json")) == read(folder / "summary.json"),
            "Statistics mismatch",
        )
        print("Verified", folder.name)
        return
    enforce(2 <= args.n <= 5000, "Count out of bounds")
    paths = (
        "bench_v11_census.cpp",
        "bench_v11_census.h",
        "bench_v11_census_local.cpp",
        "bench_v11_census_9.cpp",
        "bench_v11_census.py",
        "catalog_controls.h",
        "catalog_observation.h",
        "catalog_dispatch.h",
        ".work/census9.exe",
        ".work/census10.exe",
        ".work/census11.exe",
    )
    folder.mkdir(exist_ok=False, parents=True)
    records = dict(
        start=stamp(), n=args.n, sha={Path(k).name: digest(ROOT / k) for k in paths}, arms={}
    )
    with isolated() as (_, name):
        for arm in ARMS:
            records["arms"][arm] = invoke(name, arm, args.n)
            print(stamp(), arm, flush=True)
    records["end"] = stamp()
    exclusive(folder / "raw.json", records)
    exclusive(folder / "summary.json", analyze(records))


if __name__ == "__main__":
    p = ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--n", type=int, default=1000)
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
