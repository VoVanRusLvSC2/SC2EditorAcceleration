"""Offline summary of sc2_fps_ab evidence. Never opens an Editor or modifies a trial."""

import argparse
import json
from pathlib import Path
from statistics import median

from PIL import Image, ImageChops, ImageStat

from bench_playback import summarize
from sc2_fps_ab import dump, order, phases, verify


def paired(values, higher=False, equivalent=False):
    if not values:
        return None
    x, y = zip(*values)
    diffs = [(b-a if higher else a-b) for a,b in values]
    ratios = [b/a if higher else a/b for a,b in values] if min(*x,*y)>0 else None
    return dict(raw=values, n=len(x), wins=sum(v>0 for v in diffs), before=median(x), after=median(y),
                beforeRange=[min(x),max(x)], afterRange=[min(y),max(y)],
                medianDifference=median(diffs), deltaRange=[min(diffs),max(diffs)],
                percent=median([100*d/a for d,a in zip(diffs,x)]) if min(x)>0 else None,
                pairedRatios=ratios, ratio=median(ratios) if ratios else None,
                stableDouble=bool(equivalent and ratios and len(x)>=5 and
                                  median(ratios)>=2 and sum(r>=2 for r in ratios)*5>=4*len(x)))


def image_delta(first, second):
    with Image.open(first) as a, Image.open(second) as b:
        if a.size != b.size:
            raise ValueError("Reference image size changed")
        delta = ImageChops.difference(a.convert("RGB"),b.convert("RGB"))
        return dict(size=a.size, meanAbsoluteRGB=ImageStat.Stat(delta).mean,
                    different=bool(delta.getbbox()))


def read(path):
    return json.loads(path.read_text("utf8"))


def evidence(folder, mode, config, attempt):
    report = read(folder/"capture/result.json")
    verify(report, "\n".join(attempt["evidence"]), mode, attempt["run"], config["terrain"], config["profile"])
    phases(folder, report, mode)
    frames = [tuple(map(int,line.split(","))) for line in (folder/"evidence.frames").read_text().splitlines()]
    for p in report["passes"]:
        end = min(p["endTick"],p["startTick"]+30*p["frequency"]) if config["terrain"] else p["endTick"]
        ticks = [t for t,w,r in frames if w==p["viewport"] and r==p["root"] and
                 p["startTick"]<=t<=end]
        if len(ticks)<2 or (ticks[0],ticks[-1])!=(p["firstTick"],p["lastTick"]):
            raise ValueError("Wrong time range")
        measured = summarize(ticks,p["frequency"])
        if any(v != p[k] for k,v in measured.items()):
            raise ValueError("Different frame data")
        if config["terrain"] and (len(p["positions"])!=60 or p["elapsedSeconds"]>31):
            raise ValueError("Truncated or late motion")
        del p["frameMs"]
    names = ("origin.png","shifted.png") if config["terrain"] else ("camera-frame-1.png","camera-frame-2.png")
    report["images"] = names
    report["inRunDelta"] = image_delta(*(folder/"capture"/name for name in names))
    if config["terrain"] and not report["inRunDelta"]["different"]:
        raise ValueError("No visible change")
    return report


def compare(directory):
    config = read(directory/"configuration.json")
    trials, groups, deltas = {}, {}, {}
    for folder in sorted(directory.glob("[0-9]*-?")):
        name = folder.name
        number,mode = name.split("-")
        info = trials[name] = dict(valid=False)
        try:
            meta = read(folder/"attempt.json")
            info["attempt"] = meta
            if not meta.get("ok"):
                continue
            if mode not in order(int(number)-1,config["legacy"]) or mode!=meta["mode"]:
                raise ValueError("Unexpected mode")
            report = evidence(folder,mode,config,meta)
            info.update(valid=True, result=report)
            groups.setdefault(int(number),{})[mode] = (folder,report)
        except Exception as exc:
            info["rejected"] = str(exc)
    comparisons, exclusions = {}, {}
    for pair in ("AB","LA","LB"):
        valid = []
        for number,group in sorted(groups.items()):
            if not all(m in group for m in pair):
                continue
            (a,x),(b,y) = (group[m] for m in pair)
            key = str(number)+pair
            try:
                if x["map"]!=y["map"] or x["shaderCache"]!=y["shaderCache"] or x["instance"]==y["instance"]:
                    raise ValueError("Document, cache or worker mismatch")
                if any(i["viewportSize"]!=j["viewportSize"] or i.get("positions")!=j.get("positions")
                       for i,j in zip(x["passes"],y["passes"])):
                    raise ValueError("Different viewports or camera paths")
                deltas[key] = [image_delta(a/"capture"/p,b/"capture"/p) for p in x["images"]]
                valid.append((x,y))
            except Exception as exc:
                exclusions[key] = str(exc)
        if valid:
            comparisons[pair] = [{key:paired([(x["passes"][i][key],y["passes"][i][key]) for x,y in valid],
                                              higher=key=="averageFps")
                                  for key in ("averageFps","meanFrameMs","p50FrameMs","p95FrameMs",
                                              "p99FrameMs","slowestOnePercentMeanMs","over50ms")}
                                 for i in range(2)]
    return dict(config=config,trials=trials,comparisons=comparisons,excluded=exclusions,
                imageDifferences=deltas,manualReview="Review images, scene clock and external load before accepting equivalence.")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory",type=Path)
    folder=parser.parse_args().directory
    data=compare(folder)
    dump(folder/"comparisons.json",data)
    for name,item in data["trials"].items():
        print(name,item["valid"],item.get("rejected",""))
