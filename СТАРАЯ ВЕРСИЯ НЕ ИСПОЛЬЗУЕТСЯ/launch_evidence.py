"""Classify startup evidence offline. No runtime interaction with the editor."""
from math import isfinite

MODERN = {"V9", "V10"}
DISABLED = {"off", "V9-off", "V10-off"}
STOCK = {"V0", "stock"}
ATTACHED = {"UI": "attached-ui", "Triggers": "attached-triggers", "Data": "attached-widths",
            "Terrain": "attached-tree", "Cutscenes": "attached-list"}
WORK = {"UI": {"module-deferred", "branch", "path-hit"}, "Triggers": {"module-deferred", "branch", "path-hit"},
        "Data": {"width-hits"}, "Terrain": {"palette-show", "reset"},
        "Cutscenes": {"materialized", "remove"}}

def catalog_records(lines, pid, tid=None):
    """No substring matches on PID, window handles or event names."""
    for line in lines:
        fields = line.split()
        if len(fields)!=8 or fields[6]!=f"pid={pid}" or (tid is not None and fields[7]!=f"tid={tid}"):
            continue
        try:
            int(fields[7].removeprefix("tid="))
            yield int(fields[0]), int(fields[1],16), int(fields[2]), fields[3], int(fields[4]), int(fields[5])
        except ValueError:
            continue

def classify(variant, module, pid, events, lines, origin, end, editor_sha, supported_sha):
    timeline = {}
    evidence = dict(phaseSeconds=timeline, observerVerified=False, targetWork=False,
                    moduleAttached=None, launchVerified=False, catalogObserved=False,
                    diagnosticOnly=True, pairsEligible=False)
    if not pid or not isfinite(origin) or not isfinite(end) or origin>end:
        return evidence
    records = list(catalog_records(lines,pid))
    evidence["catalogObserved"] = bool(records)
    if variant in STOCK:
        evidence["launchVerified"] = not events and not records
        return evidence
    relevant = [e for e in events if isinstance(e.get("qpc"),(int,float)) and origin<=e["qpc"]<=end]
    allowed = {"python-entry","editor-identity","compatibility","editor-created","hook-registered",
               "catalog-wait","hook-error","catalog-idle","anchor-ready","index-complete",
               "search-complete","rows-applied","browse-highlighted"}
    for e in sorted(relevant,key=lambda item:item["qpc"]):
        name=e.get("event")
        if name in allowed and e.get("pid",pid)==pid:
            if name=="rows-applied" and not e.get("count",0):
                continue
            timeline.setdefault(name,round(e["qpc"]-origin,7))
    created=[e for e in events if e.get("event")=="editor-created"]
    if len(created)!=1 or created[0].get("pid")!=pid or created[0] not in relevant:
        return evidence
    start=created[0]["qpc"]
    reasons=[e.get("reason") for e in relevant if e.get("event")=="compatibility" and e["qpc"]<=start]
    if variant in DISABLED:
        evidence["launchVerified"]=(not records and reasons==["disabled"] and
                                    created[0].get("hook") is False and "hook-registered" not in timeline)
        return evidence
    tid=created[0].get("tid")
    identities=[e.get("sha256") for e in relevant if e.get("event")=="editor-identity" and e["qpc"]<=start]
    if not tid or identities!=[supported_sha] or editor_sha!=supported_sha or reasons!=["compatible"]:
        return evidence
    evidence["launchVerified"]=True
    callbacks=[e for e in relevant if e.get("event")=="hook-registered" and e["qpc"]>=start
               and e.get("pid",pid)==pid and e.get("tid",tid)==tid and e.get("code")==0]
    if len(callbacks)!=1 or "hook-error" in timeline:
        return evidence
    attempt=callbacks[0].get("attempt")
    waits=[e for e in relevant if e.get("event")=="catalog-wait"]
    if (attempt==1 and waits) or (attempt==2 and (len(waits)!=1 or waits[0].get("code")!=87
            or not start<=waits[0]["qpc"]<=callbacks[0]["qpc"])) or attempt not in (1,2):
        return evidence
    ready=False
    windows=set()
    expected=ATTACHED.get(module)
    evidence["moduleAttached"]=False if expected else None
    for tick, hwnd, _, event, count, detail in catalog_records(lines, pid, tid):
        if event=="extension-ready":
            ready=True
        if not ready or not hwnd:
            continue
        if event==expected:
            windows.add(hwnd)
            evidence["moduleAttached"]=True
        if hwnd in windows and event in WORK.get(module,()) and count>0:
            evidence["targetWork"]=True
        if event in {"tree-end","width-end","discard"}:
            windows.discard(hwnd)
    evidence["observerVerified"]=ready and (not expected or evidence["moduleAttached"])
    # Text has no instrumented catalog action. Rows-applied is a helper event,
    # never proof of a selection in the editor itself.
    evidence["diagnosticOnly"]=not (expected and evidence["observerVerified"] and evidence["targetWork"])
    return evidence
