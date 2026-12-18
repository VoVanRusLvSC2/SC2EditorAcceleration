"""Safety and identity rules for one supervised series on WinSta0\\Default.

No editor launch code here. Failed/partial attempts consume their own slot.
"""

import hashlib
import json
import time
from datetime import datetime, timezone
from pathlib import Path

from v11_readiness import InvalidRun

ROUTE = ("Text", "UI", "Triggers", "Data")
SERIES = (("stock",), ("V10",), ("V11",), ("stock", "V11-control"))
DEADLINE_S = 175
COOL_S = 600
MAX_STARTS = len(SERIES)


def enforce(ok, why):
    if not ok:
        raise InvalidRun(why)


def read(path):
    return json.loads(path.read_text("utf8"))


def stamp():
    return datetime.now(timezone.utc).isoformat()


def exclusive(path, data):
    with path.open("x", encoding="utf8", newline="\n") as out:
        json.dump(data, out, indent=2, allow_nan=False)
        out.write("\n")


def update(path, data):
    tmp = path.with_suffix(".tmp")
    with tmp.open("w", encoding="utf8", newline="\n") as out:
        json.dump(data, out, indent=2, allow_nan=False)
        out.write("\n")
    tmp.replace(path)


class Series:
    """The supervised CLI has a single fixed run directory per source tree."""

    def __init__(self, base: Path):
        self.base = base
        self.header = base / "series.json"
        self.stop_file = base / "stop.json"
        self.review_file = base / "observer-review.json"
        self.fault_file = base / "subsequent-fault.json"

    def initialize(self, *, session_utc, stable):
        enforce(stable, "Wait for stable graphics")
        start = datetime.fromisoformat(session_utc)
        enforce(
            start.tzinfo is not None and 0 <= time.time() - start.timestamp(),
            "Need a valid UTC monitoring origin",
        )
        self.base.mkdir(parents=True, exist_ok=False)
        exclusive(
            self.header,
            dict(
                created=stamp(),
                monitor_from=start.astimezone(timezone.utc).isoformat(),
                stable=True,
                route=ROUTE,
                max_runs=MAX_STARTS,
            ),
        )

    def monitor_span(self):
        conf = read(self.header)
        enforce(conf.get("stable") is True, "Stability not established")
        enforce(
            tuple(conf["route"]) == ROUTE and conf["max_runs"] == MAX_STARTS,
            "Series protocol changed",
        )
        seconds = time.time() - datetime.fromisoformat(conf["monitor_from"]).timestamp()
        enforce(seconds >= 0, "Monitoring origin in the future")
        return max(COOL_S, seconds)

    def stop(self, reason):
        if not self.stop_file.exists():
            exclusive(self.stop_file, dict(time=stamp(), reason=reason))
        elif not self.fault_file.exists():
            exclusive(self.fault_file, dict(time=stamp(), reason=reason))

    def observer_interruption(self):
        # The plan distinguishes a stopped attempt from a graphics/health stop.
        # Keep the original reservation, fault marker and partial results immutable.
        enforce(not self.fault_file.exists(), "Series stopped after a subsequent fault")
        if not self.stop_file.exists():
            enforce(not self.review_file.exists(), "Missing original interruption")
            return False
        enforce(self.review_file.is_file(), "Series stopped after a fault")
        review = read(self.review_file)
        result = self.base / "1/result.json"
        for path, key in ((self.stop_file, "markerSHA"), (result, "attemptSHA")):
            enforce(
                hashlib.sha256(path.read_bytes()).hexdigest() == review[key],
                "Changed partial record",
            )
        enforce(
            read(self.stop_file)["reason"] == "Interrupted supervised measurement",
            "Only a measurement interruption can be reviewed",
        )
        r = read(result)
        enforce(
            r["index"] == 1
            and r["variant"] == "stock"
            and not r["clean"]
            and not r["normalExit"]
            and not r["concurrent"]
            and r["error"] == "Confirmation timeout"
            and 0 < r["duration"] < 180
            and all(
                r[k] is True
                for k in (
                    "sourceOK",
                    "copyOK",
                    "pidVerified",
                    "driverOK",
                    "librariesVerified",
                    "inputsOK",
                    "defaultDesktop",
                )
            )
            and all("cleared" in x and x["cleared"] - x["at"] < 5 for x in r["busy"]),
            "Not a safe observation interruption",
        )
        enforce(
            len(r["steps"]) == 2
            and r["steps"][0]["module"] == "Text"
            and r["steps"][0]["confirmed"],
            "Stock Text never confirmed",
        )
        ui = r["steps"][1]
        enforce(
            ui["module"] == "UI"
            and ui["probes"] == 1
            and ui["blocked"] > 0
            and ui["proof"]["reply_failures"] == 0
            and "reply" in ui["offset_ns"]
            and not ui["confirmed"]
            and ui["read_only"],
            "Unexplained interruption",
        )
        enforce(
            all(
                review[k] is True
                for k in (
                    "stable",
                    "displayChecked",
                    "applicationChecked",
                    "observerStoppedJob",
                    "dialogRegressionPassed",
                    "excludedFromComparison",
                )
            ),
            "Incomplete manual review",
        )
        return True

    def prior(self):
        interrupted = self.observer_interruption()
        self.monitor_span()
        previous = []
        for i in range(1, MAX_STARTS + 1):
            d = self.base / str(i)
            if not d.exists():
                continue
            enforce(
                i == len(previous) + 1 and (d / "result.json").is_file(), "Interrupted reservation"
            )
            r = read(d / "result.json")
            enforce(
                r.get("index") == i and r["variant"] in SERIES[i - 1], "Unexpected run sequence"
            )
            if interrupted and i == 1:
                previous.append(r)
                continue
            enforce(
                r.get("clean")
                and r.get("normalExit")
                and r.get("sourceOK")
                and r.get("copyOK")
                and r.get("pidVerified")
                and r.get("defaultDesktop")
                and r.get("librariesVerified")
                and r.get("driverOK")
                and 0 < r.get("duration", 0) < 180
                and not r.get("error")
                and not r.get("concurrent"),
                "Previous run did not finish cleanly",
            )
            steps = r.get("steps", [])
            enforce(
                isinstance(steps, list)
                and len(steps) >= 4
                and tuple(row["module"] for row in steps[:4]) == ROUTE,
                "Previous route incomplete",
            )
            enforce(
                all(row["confirmed"] and not row.get("error") for row in steps),
                "Missing prior responses",
            )
            previous.append(r)
        return previous

    def next(self, variant, identity, *, now=None, clock=None):
        previous = self.prior()
        index = len(previous) + 1
        enforce(index <= MAX_STARTS, "All four attempts consumed")
        enforce(variant in SERIES[index - 1], "Unexpected variant")
        for r in previous:
            for field in ("fixture", "mapSHA", "editorSHA", "protocolSHA", "originMode"):
                if field == "protocolSHA" and not r["clean"] and r["index"] == 1:
                    enforce(
                        read(self.review_file)["revisedProtocolSHA"] == identity[field],
                        "Unreviewed measurement protocol",
                    )
                    continue
                enforce(r[field] == identity[field], "Changed test input: " + field)
            if r["variant"] == "V11" and variant == "V11-control":
                for field in ("launcherSHA", "catalogSHA", "helperSHA", "sourcesSHA"):
                    enforce(r[field] == identity[field], "Changed V11 build")
        if previous:
            last = previous[-1]
            wall = (now if now is not None else time.time()) - last["closedUnix"]
            current = clock if clock is not None else time.monotonic()
            mono = current - last["closedClock"]
            # A planned restart was recorded after the interrupted first attempt.
            # The prior QPC epoch is no longer available. Require a new, full
            # monotonic cooldown after review, in addition to the wall interval.
            if not last["clean"] and last["index"] == 1:
                review = read(self.review_file)
                if review.get("plannedRestart"):
                    mono = current - review["reviewClock"]
                    wall = min(
                        wall, (now if now is not None else time.time()) - review["reviewUnix"]
                    )
            pause = min(wall, mono)
            enforce(pause >= COOL_S, "Wait for cooldown (%d s)" % (COOL_S - int(pause)))
        return index

    def reserve(self, variant, identity):
        index = self.next(variant, identity)
        path = self.base / str(index)
        path.mkdir(exist_ok=False)
        record = dict(index=index, variant=variant, clean=False, start=stamp(), **identity)
        exclusive(path / "result.json", record)
        return path, record
