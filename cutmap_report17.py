"""Reproduce the local cutmap review from explicit, independently validated pairs."""
import argparse
import csv
import html
import json
from pathlib import Path
from statistics import median
import audit_grid17
import bench17


def read(path):
    return json.loads((path/"run.json").read_text(encoding="utf8"))


def render(root,manifest):
    groups=json.loads(manifest.read_text(encoding="utf8"))
    data=root/"cutmap"
    out=root/"report/cutmap"
    out.mkdir(parents=True,exist_ok=True)
    table=[]
    rows=[]
    dll=bench17.digest(data/"release/bin/SC2EditorCatalog17.dll")
    seen=set()
    for name,pair in groups["pairs"].items():
        if len(pair)!=2 or set(pair)&seen:raise ValueError("unpaired or repeated session")
        seen.update(pair)
        paths=[data/item for item in pair]
        a,b=map(read,paths)
        if (a["desktop"]!="isolated-legacy" or a["digest"]!=bench17.digest(bench17.DUST)
                or a["variant"]!="original" or bench17.compare(paths,out/name)):
            raise ValueError("invalid pilot "+name)
        x,y=a["samples"][-1],b["samples"][-1]
        if x["name"]=="File/Open":
            if x["command"]!=25 or x["evidence"][0]!=bench17.digest(bench17.DUST.with_name("NightfallEvacuation.SC2Map")):
                raise ValueError("wrong open command or fixture")
        elif x["name"]!="Cutscenes" or x["check"]!="select-tree":
            raise ValueError("no node selected")
        left,right=x["seconds"],y["seconds"]
        total=[sum(s["seconds"] for s in r["samples"]) for r in (a,b)]
        cpu=[max(r["load"]) for r in (a,b)]
        process_cpu=[r["samples"][-1]["process"]["cpuSeconds"]-r["samples"][-2]["process"]["cpuSeconds"] for r in (a,b)]
        if min(process_cpu)<0:raise ValueError("invalid process counters")
        delta=100*(right/left-1)
        library=b["library"]
        rows.append([name,x["name"],b["variant"],library,left,right,round(delta,2),
                     *[round(v,5) for v in total],*cpu,*process_cpu,x["reply"],y["reply"]])
        tag="Preview" if library==dll else "Опыт"
        table.append(f'<tr><td><a href="{html.escape(name)}/index.html">{x["name"]}</a></td>'
                     f'<td>{tag} · {library[:8]}</td><td>{left:.2f}</td><td>{right:.2f}</td>'
                     f'<td class="{"loss" if delta>0 else "win"}">{delta:+.1f}%</td>'
                     f'<td>{total[0]:.2f} → {total[1]:.2f}</td><td>{cpu[0]:.1f} → {cpu[1]:.1f}</td></tr>')
    if {r[1] for r in rows if r[3]==dll}!={"File/Open","Cutscenes"}:
        raise ValueError("both release pilots required")
    maps=[r for r in rows if r[3]==dll and r[1]=="File/Open"]
    filecpu1,filecpu2=[median(r[k] for r in maps) for k in (11,12)]
    series=[r for r in rows if r[3]==dll and r[1]=="Cutscenes"]
    if bench17.compare([data/item for r in series for item in groups["pairs"][r[0]]],out/"scene"):
        raise ValueError("invalid Cutscene series")
    original,preview,tot1,tot2=[median(r[k] for r in series) for k in (4,5,7,8)]
    wins=sum(r[5]<r[4] for r in series)
    cpu1,cpu2,reply1,reply2=[median(r[k] for r in series) for k in (11,12,13,14)]
    with (data/"launch-setup.csv").open(encoding="utf8") as f:
        setup=list(csv.DictReader(f))
    if (len(setup)!=12 or len({s['map_bytes'] for s in setup})!=1 or
        {(int(s['pair']),s['stage']) for s in setup}!={(i,key) for i in range(6) for key in ("old","direct")}):
        raise ValueError("unpaired launch setup")
    old,fast=[median(float(s["setup_ms"]) for s in setup if s["stage"]==tag) for tag in ("old","direct")]
    with (out/"cutmap.csv").open("w",encoding="utf8",newline="") as stream:
        writer=csv.writer(stream,lineterminator="\n")
        writer.writerow("pair action variant dll original_s trial_s delta_pct original_sum_s trial_sum_s original_load_pct trial_load_pct original_cpu_s trial_cpu_s original_reply_s trial_reply_s".split())
        writer.writerows(rows)
    trial=audit_grid17.inspect(data/groups["models"])
    if trial["scenario"]!="Models" or not trial["interleaved"]:raise ValueError("wrong diagnostic")
    if read(data/groups["models"])["digest"]!=bench17.digest(bench17.DUST):raise ValueError("wrong Models map")
    a,b,c=(trial[key]/1000 for key in ("native_us","trial_us","miss_us"))
    page=f"""<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>V17 Preview · Карта, Cutscenes и Models</title>
<style>body{{background:#f4f6fb;color:#142841;font:16px/1.55 Segoe UI,sans-serif;max-width:1100px;margin:4% auto;padding:0 20px}}
h1{{font-size:clamp(28px,4vw,42px);margin:8px 0}}h2{{margin:30px 0 6px;font-size:22px}}a{{color:#195baa}}
table{{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums;background:white}}
td,th{{padding:10px;text-align:right;border-bottom:1px solid #dfe4ea}}th{{background:#193651;color:white}}
td:nth-child(-n+2),th:nth-child(-n+2){{text-align:left}}.win{{color:#087454}}.loss{{color:#a73524}}
div{{overflow:auto}}p{{max-width:96ch}}aside{{border-left:4px solid #b56226;padding-left:14px}}</style>
<a href="../index.html">← Первое открытие окон</a>
<h1>Карта, Cutscenes и Models</h1>
<aside>V17 Preview · 98745 · D3D9 · Изолированные процессы. Каждая строка представляет одну пару.
Статистики для выпуска Stable пока нет. Ускорения в Auto отключены.</aside>
<h2>Первое открытие Cutscenes</h2>
<p><a href="scene/index.html">Медианы для одной DLL</a> · {original:.2f} → {preview:.2f} с
(×{original/preview:.2f}). Сумма шагов с запуском {tot1:.2f} → {tot2:.2f} с.
Количество пар с меньшим ожиданием {wins} из {len(series)}. Контрольная точка — выбор узла дерева.
Физическая отрисовка первого кадра и FPS не измерялись.</p>
<p>До ответа окна {reply1:.2f} → {reply2:.2f} с. Медиана процессорного времени редактора
между проверкой Text и проверкой Cutscenes составила {cpu1:.2f} → {cpu2:.2f} с по всем потокам.
Счётчик включает проверку стабильности окна. На полное ожидание влияют также планирование потоков и ввод-вывод.</p>
<h2>Время до действия в редакторе</h2>
<p>Строки Preview относятся к локальной сборке {dll[:8]}. У опытов с другими DLL и настройками свои результаты.
Отрицательная разница означает сокращение ожидания. Ссылки открывают подробности каждого измерения.</p>
<div><table><thead><tr><th>Команда</th><th>Сборка</th><th>Оригинал, с</th><th>V17, с</th>
<th>Разница</th><th>С запуском, с</th><th>Фон CPU, %</th></tr></thead>
<tbody>{''.join(table)}</tbody></table></div>
<p>Сумма складывается из измеренных шагов с запуска до Text, затем до выбора узла в Cutscenes на Dustline Junction
или до выбора в Triggers и открытия копии Nightfall Evacuation через File/Open.
Время File/Open включает работу стенда с копией, диалог, активацию и проверку выбора в дереве.
Сравнивались контрольные подписи, структура и хеши карт. Кэш ОС не сбрасывался.
Фон CPU приведён по максимуму за запуск. Измерения выше 25% исключены.</p>
<p>Для File/Open в Preview процессорное время редактора между проверками Triggers и активной карты
составило {filecpu1:.2f} → {filecpu2:.2f} с. Полное ожидание пользователя в этом опыте выросло.</p>
<h2>Открытие карты из утилиты</h2>
<p>Для одной опции «Карта · чтение при запуске» без мониторинга редактор получает путь сразу.
На шести парах медиана подготовки команды снизилась с {old:.1f} до {fast:.2f} мс.
Это замер до создания процесса. Время чтения и активации карты редактором в него не входит.</p>
<h2>Models · Чередование записей внутри одного открытия</h2>
<p>В первом столбце из {trial['column0'][0]} записей повторялись {trial['primary_repeats']}.
После 64 штатных повторов проверено по {trial['interleaved']} строк каждым способом.
Штатная запись заняла {a:.1f} мс, повторное использование с проверками {b:.1f} мс.
Проверка остальных строк добавила {c:.1f} мс. Разность в этом опыте составила {a-b-c:.1f} мс.</p>
<p>Совпали параметры и порядок {trial['changing']} пар уведомлений редактора. Событие доступности и отмена
проверены на стенде Windows. Внутренние действия самого контрола полностью не подтверждены.
Опыт доступен в отдельной диагностической DLL. Выигрыш для всего окна Models пока не установлен.</p>
<p><a href="cutmap.csv">Сводка с вариантами и SHA-256</a></p></html>"""
    (out/"index.html").write_text(page,encoding="utf8")


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("root",type=Path)
    parser.add_argument("manifest",type=Path)
    args=parser.parse_args()
    render(args.root,args.manifest)
