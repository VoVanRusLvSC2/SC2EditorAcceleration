"""SC2 benchmark driver and fail-closed report for private Editor pilots."""
import argparse
import csv
import hashlib
import html
import json
import math
import os
from pathlib import Path
import statistics
import subprocess
import sys
import time
from acceleration17 import HOME, DLL, FEATURES
from priority17 import SCENARIOS
from catalog_launch import SUPPORTED
from direct_open import FLAGS
from load16 import LIMIT

ROOT=Path(__file__).resolve().parent
RESEARCH=Path(os.environ.get("SC2_RESEARCH",r"E:\SK2\Decompilator Blizzards\IDA\SC2Editor-RecoveredCpp\Shared\Research"))
DUST=ROOT.parent/".work/fixtures/DustlineJunction.SC2Map"
ALL="v17+"+"+".join(("assets","scene","grid","links","jump","priority"))
BIN=HOME/"bin"


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f,"sha256").hexdigest()


def activation17(run,events):
    features=set(run["variant"].split("+"))
    actions={s["name"] for s in run["samples"]}
    if not (("map-open" in features and "File/Open" in actions) or
            ("scene-reuse" in features and "Cutscenes" in actions)):
        return
    records=[row for row in csv.reader(events.splitlines()) if len(row)==4]
    def positive(label,column):
        return any(row[1]==label and row[column].isdecimal() and int(row[column])>0 for row in records)
    if "map-open" in features and "File/Open" in actions:
        if not positive("map17-dialog",2) or not positive("map17-confirm",3):
            raise ValueError("missing map confirmation")
    if "scene-reuse" in features and "Cutscenes" in actions:
        if ("scene-failure" in events or not positive("scene-topology",2) or
            not (positive("scene17-reused",2) or positive("scene17-final-label",2))):
            raise ValueError("missing Cutscene reuse")


def validate(a,b):
    if a["variant"]!="original" or b["variant"]=="original":
        raise ValueError("expected original and candidate")
    for key in ("editor","digest","desktop","modules","cache","actions"):
        if a[key]!=b[key]:
            raise ValueError("different "+key)
    if a.get("scenario")!=b.get("scenario"):raise ValueError("different scenario")
    for r in (a,b):
        if r.get('instrumented'):
            raise ValueError('diagnostic recording')
        if r["editor"]!=SUPPORTED or not r["valid"] or not r["complete"] or r.get("error"):
            raise ValueError("incomplete or excluded")
        if len(r["load"])!=len(r["samples"])+1 or not all(0<=x<=LIMIT for x in r["load"]):
            raise ValueError("CPU")
        if any(not (0<s["seconds"]<3600 and s["process"]) for s in r["samples"]):
            raise ValueError("invalid measurement")
        if r.get("scenario"):
            name=r["scenario"]
            expected=["Text"]+(["Data"] if name in ("Models","Actors") else [])+[name]
            if (name not in SCENARIOS or [s["name"] for s in r["samples"]]!=expected
                    or r["samples"][-1]["check"]!="priority-action"):
                raise ValueError("wrong priority workflow")
        if any(s["name"]=="File/Open" for s in r["samples"]):
            last=r["samples"][-1]
            if ([s["name"] for s in r["samples"]]!=["Text","Triggers","File/Open"]
                    or last.get("check")!="active-map" or not last.get("command")
                    or not last.get("cycles") or len(last["evidence"][0])!=64):
                raise ValueError("unverified second document")
        if r["actions"] and "Data" in r["modules"]:
            expected=["Actors","Effects","Abilities","Behaviors","Models","Weapons","Validators","Units",
                      "search","clear","fields","XML View","Table View"]
            if [s["name"] for s in r["samples"] if s["check"]=="data-action"]!=expected:
                raise ValueError("incomplete Data workflow")
        if not r["samples"] or r["samples"][0]["name"]!="Text":
            raise ValueError("missing Text")
        if [s["name"] for s in r["samples"] if s["name"] in FLAGS]!=["Text",*r["modules"]]:
            raise ValueError("wrong module order")
        repeated=[s for s in r["samples"] if s["name"].startswith("Reopen ")]
        expected=["Reopen "+n for n in r["modules"]] if r.get("reopen") else []
        if [s["name"] for s in repeated]!=expected:
            raise ValueError("wrong reopen sequence")
        for i,s in enumerate(r["samples"]):
            if s["name"].startswith("Reopen "):
                prev=r["samples"][i-1]
                if (s["name"]!="Reopen "+prev["name"] or s["check"]!=prev["check"]
                        or s["evidence"]!=prev["evidence"]):
                    raise ValueError("changed on reopen")
        if r.get("browse_requested") and [s["name"] for s in r["samples"][-2:]]!=["Console","Browse"]:
            raise ValueError("missing Browse")
    if len(a["samples"])!=len(b["samples"]):
        raise ValueError("missing action")
    for x,y in zip(a["samples"],b["samples"]):
        if x["name"]=="File/Open" and x["command"]!=y["command"]:raise ValueError("different open command")
        if x.get("xml_before")!=y.get("xml_before"):
            raise ValueError("different starting view")
        for key in ("name","check","evidence"):
            if not x[key] or x[key]!=y[key]:
                raise ValueError(x["name"]+" different "+key)
        if x["name"]=="Terrain" and not any(i==1442 and count>0 for i,count in x["evidence"][1]):
            raise ValueError("missing terrain palette")
    if "archive" in b["variant"].split("+") and (b["variant"]=="v17+archive" or
            any(s["name"]=="Browse" for s in b["samples"])) and not b.get("archive_verified"):
        raise ValueError('missing archive activation')
    if not b.get("library"):
        raise ValueError("missing library provenance")


def percentile(values):
    return sorted(values)[math.ceil(.95*len(values))-1]


def compare(paths,out,through=None):
    if not paths or len(paths)%2:
        raise ValueError("supply an even number of consecutive run directories")
    runs=[]
    rows=[]
    reasons=[]
    key=None
    identities=set()
    for p in paths:
        r=json.loads((p/"run.json").read_text(encoding="utf8"))
        ids={(s["process"]["pid"],s["process"]["created"]) for s in r["samples"] if s.get("process")}
        if len(ids)>1 or ids & identities:
            raise ValueError("inconsistent or repeated Editor process")
        identities.update(ids)
        if (p/"events.csv").is_file() and "grid17-confirm-us," in (p/"events.csv").read_text(encoding="utf8"):
            raise ValueError("diagnostic cell timings")
        if r.get("valid") and not through:
            log=p/'events.csv'
            activation17(r,log.read_text(encoding="utf8") if log.exists() else '')
        if "archive" in r.get('variant','').split('+'):
            log=p/'events.csv'
            events=log.read_text(encoding='utf8') if log.exists() else ''
            r['archive_verified']='archive17-built,' in events and 'scene-failure' not in events
        if through:
            if (not r.get('valid') or not r.get('complete') or through not in r.get('modules',[])
                    or len(r['load'])!=len(r['samples'])+1 or not all(0<=v<=LIMIT for v in r['load'])):
                raise ValueError("invalid run or missing boundary")
            end=next(i+1 for i,s in enumerate(r["samples"]) if s["name"]==through)
            if r.get("reopen") and through!="Text":
                end+=1
            r["browse_requested"]=False
            r["samples"]=r["samples"][:end]
            r["modules"]=r["modules"][:r["modules"].index(through)+1]
            r["load"]=r["load"][:end+1]
        runs.append(r)
    for i in range(0,len(runs),2):
        a,b=runs[i:i+2]
        if b["variant"]=="original":
            a,b=b,a
        try:
            validate(a,b)
            group=(b["variant"],b["library"],b["digest"],b["desktop"],b["actions"],b["cache"],
                   [(s["name"],s["check"],s["evidence"]) for s in b["samples"]])
            if key is not None and key!=group:
                raise ValueError("different build, fixture, workflow or evidence")
            key=group
        except (ValueError,KeyError,TypeError) as exc:
            reasons.append(f"{paths[i].name} / {paths[i+1].name} — {exc}")
            continue
        rows.append((a["samples"],b["samples"]))
    out.mkdir(parents=True,exist_ok=True)
    data=[]
    def add(name,kind,x,y):
        m,n=statistics.median(x),statistics.median(y)
        delta=(n/m-1)*100
        p,q=percentile(x),percentile(y)
        data.append([name,kind,len(x),round(m,4),round(n,4),round(delta,1),round(p,4),round(q,4),
                     round((q/p-1)*100,1),sum(b<a for a,b in zip(x,y))])
    if rows:
        for i,s in enumerate(rows[0][0]):
            add(s["name"],s["check"],*[ [pair[j][i]["seconds"] for pair in rows] for j in (0,1)])
        add("Сумма после Text","sum",*[[sum(s["seconds"] for s in pair[j][1:]) for pair in rows] for j in (0,1)])
    headers=["Этап","Проверка","Пар","Штатно, с","Опыт, с","Δ %","p95 исх.","p95 опыт","Δ p95 %","Побед"]
    with (out/"compare.csv").open("w",encoding="utf-8-sig",newline="") as stream:
        writer=csv.writer(stream)
        writer.writerows([headers,*data])
    report="""<!doctype html><html lang="ru"><meta charset="utf-8">
<title>SC2 Editor · V17</title><style>
body{max-width:1100px;margin:4% auto;padding:0 20px;font:16px/1.5 Segoe UI;background:#f6f7fa;color:#17233c}
h1{font-size:32px;margin:.2em 0}header{color:#345479;letter-spacing:1px}
table{width:100%;border-collapse:collapse;background:white;font-variant-numeric:tabular-nums}
td,th{padding:7px;text-align:right;border-bottom:1px solid #dfe4ea}
th{background:#1d3454;color:white}td:first-child,th:first-child{text-align:left}
.win{color:#087454;background:#e7f8f2}.loss{color:#973730;background:#fff0eb}
small{overflow-wrap:anywhere}tr:last-child{font-weight:bold}</style>
<header>SC2 EDITOR ACCELERATION · V17 / 98745</header><h1>Время до ответа редактора</h1>
<p>Пробная серия. Включение в Auto заблокировано.
Первый кадр и задержка физического ввода не подтверждены. Отрицательная разница означает сокращение ожидания.
Для малой выборки p95 практически равен максимуму.</p>"""
    esc=lambda x:html.escape(str(x))
    if through:
        report+=f'<p><b>Срез до {esc(through)} включительно.</b> Последующие этапы исключены во всех запусках.</p>'
    if rows:
        report+=f"<p>{esc(basename(runs))} · {esc(key[3])} · {esc(key[0])} · {len(rows)} пар</p><small>DLL SHA-256 {esc(key[1])}</small>"
        report+="<table><tr>"+"".join("<th>"+esc(h)+"</th>" for h in headers)+"</tr>"
        for row in data:
            report+="<tr>"
            for i,v in enumerate(row):
                cls=("win" if v<0 else "loss") if i in (5,8) else ""
                report+=f'<td class="{cls}">{esc(v)}</td>'
            report+="</tr>"
        report+="</table>"
    report+="""<p>Text включает запуск и открытие карты. В изолированных сериях расширение подключается после Text.
Сумма после Text складывает времена этапов одной сессии. Паузы стенда между этапами исключены.
select-tree проверяет выбор узла, read-list читает подписи, data-action проверяет состояние списка,
stable-controls проверяет стабильность элементов управления.
Reopen означает повторное открытие из меню после уничтожения первого окна.
Время закрытия в измерение не входит.</p>"""
    report+="<p>Исключено пар — "+str(len(reasons))+"</p>"+"".join("<p>"+esc(r)+"</p>" for r in reasons)
    (out/"index.html").write_text(report+"</html>",encoding="utf8")
    print(out/"index.html",len(rows),"valid",reasons)
    return 0 if rows and not reasons else 1


def basename(runs):
    return ", ".join(sorted(set(r.get("map","?") for r in runs)))


def replay():
    raw=subprocess.check_output([BIN/"replay17.exe",RESEARCH/"families218.csv"],text=True)
    data=subprocess.check_output([BIN/"replay_data17.exe",RESEARCH/"instances597.csv"],text=True)
    (HOME/"data-replay.csv").write_text(data,encoding="utf8")
    print(data,end="")
    (HOME/"replay.csv").write_text(raw,encoding="utf8")
    print(raw,end="")
    return 0


def verify():
    replay()
    for test,cells in (("test_grid16","0"),("test_grid16","1"),("test_scene15","0")):
        subprocess.run([BIN/(test+".exe")],env=dict(os.environ,SC2_V16_CELLS=cells,SC2_V17_ASSETS="1"),check=True)
    subprocess.run([sys.executable,"-B","-X","utf8","-m","unittest","test_v17","test_suite17","test_v13","test_load16","test_data16","test_catalog_launch","test_opening_identity","test_jump16","test_evidence16"],check=True,cwd=ROOT)
    print("DLL",digest(DLL))
    return 0


def baseline(opts):
    target=getattr(opts,"open_map",None)
    if target and (opts.scenario or opts.modules is not None or opts.actions or opts.reopen or opts.browse):
        raise ValueError("--open-map uses the dedicated Text → Triggers → File/Open workflow")
    if opts.scenario and (opts.actions or opts.reopen or opts.browse or opts.modules is not None):
        raise ValueError("use one scenario per fresh process")
    if opts.variant=="v17+archive" and not opts.browse:
        raise ValueError("archive requires --browse")
    if opts.etw and opts.pairs:
        raise ValueError("ETW is a separate diagnostic")
    if opts.variant not in ("original","v16"):
        name,*features=opts.variant.split("+")
        if name!="v17" or not features or (features!=['browse'] and not set(features)<=set(FEATURES)):
            raise ValueError("v17+"+"+".join(FEATURES))
    if opts.pairs and opts.variant=="original":
        raise ValueError("specify candidate variant for paired runs")
    series=HOME/"runs"/time.strftime("%Y%m%d-%H%M%S")
    series.mkdir(parents=True)
    order=[]
    for i in range(opts.pairs):
        order.extend([opts.variant,"original"] if i%2 else ["original",opts.variant])
    paths=[]
    for i,variant in enumerate(order or [opts.variant]):
        folder=series/str(i+1)
        paths.append(folder)
        args=[sys.executable,"-X","utf8","-B",ROOT/"live17.py",folder,opts.map.resolve(),variant,"--dll",DLL]
        args.extend(["--backend",opts.backend])
        if opts.scenario:args.extend(["--scenario",opts.scenario])
        if target:args.extend(["--open-map",target.resolve(strict=True)])
        if opts.etw:args.append('--etw')
        if opts.actions:args.append("--actions")
        if opts.reopen:args.append("--reopen")
        if opts.browse:args.append("--browse")
        if opts.modules is not None:args.extend(["--modules",*opts.modules])
        print(folder,variant,flush=True)
        status=subprocess.run(args,cwd=ROOT).returncode
        if status:
            print("Series stopped, run excluded",folder)
            return status
    if opts.etw and opts.scenario:
        from hot17 import report
        report(paths[0])
    return compare(paths,series) if opts.pairs else 0


def main():
    parser=argparse.ArgumentParser()
    subs=parser.add_subparsers(dest="action",required=True)
    for key in ("verify","replay"):subs.add_parser(key)
    diagnostic=subs.add_parser("profile")
    diagnostic.add_argument("--scenario",choices=SCENARIOS,required=True)
    diagnostic.add_argument("--map",type=Path,default=DUST)
    diagnostic.add_argument("--backend",choices=("legacy","vulkan"),default="legacy")
    diagnostic.add_argument("--variant",default="original")
    diagnostic.set_defaults(actions=False,reopen=False,browse=False,modules=None,etw=True,pairs=0)
    run=subs.add_parser("baseline")
    run.add_argument("--scenario",choices=SCENARIOS)
    run.add_argument("--open-map",type=Path,help="second private archive in the same instance")
    run.add_argument("--backend",choices=("legacy","vulkan"),default="legacy")
    run.add_argument("--map",type=Path,default=DUST)
    run.add_argument("--etw",action="store_true")
    run.add_argument("--actions",action="store_true")
    run.add_argument("--reopen",action="store_true")
    run.add_argument("--browse",action="store_true")
    run.add_argument("--modules",nargs="*",choices=[k for k in FLAGS if k!="Text"])
    run.add_argument("--variant",default="original",help="original / v16 / "+ALL)
    run.add_argument("--pairs",type=int,choices=range(0,51),default=0)
    run.add_argument("--suite",choices=["priority"])
    run.add_argument("--cold",action="store_true")
    run.add_argument("--primary",action="store_true")
    gate=subs.add_parser("gate")
    gate.add_argument("folder",type=Path,nargs="?")
    report=subs.add_parser("compare")
    report.add_argument("paths",type=Path,nargs="+")
    report.add_argument("--through",choices=tuple(FLAGS))
    report.add_argument("--out",type=Path,default=HOME/"report/manual")
    opts=parser.parse_args()
    if opts.action=="gate":
        from suite17 import gate
        return gate(opts,validate,digest)
    if opts.action=="baseline":
        if opts.suite:
            if opts.open_map:parser.error("--open-map requires a separate series")
            from suite17 import run as suite
            return suite(opts,validate,digest)
        if opts.primary or opts.cold:parser.error("--primary / --cold require --suite priority")
    if opts.action=="compare":return compare(opts.paths,opts.out,opts.through)
    if opts.action in ("baseline","profile"):return baseline(opts)
    return verify() if opts.action=="verify" else replay()


if __name__=="__main__":
    sys.exit(main())
