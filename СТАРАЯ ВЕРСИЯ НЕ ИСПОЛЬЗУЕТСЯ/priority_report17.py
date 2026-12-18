"""Reproduce the local Dustline review. Every group is an independent pilot."""
import argparse
import csv
import html
import json
from pathlib import Path
from statistics import median

import bench17
from priority17 import SCENARIOS
from foreground17 import activation


def render(root,manifest):
    groups=json.loads(manifest.read_text(encoding="utf8"))
    out=root/"report"
    out.mkdir(exist_ok=True,parents=True)
    table=[]
    summaries=[]
    for group in (*SCENARIOS,"UIFinal"):
        name="UI" if group=="UIFinal" else group
        caption="UI · контроль" if group=="UIFinal" else name
        runs=[root/p for p in groups[group]]
        if not runs or len(runs)%2:raise ValueError("unpaired "+name)
        arms=[[],[]]
        flags=[]
        for path in runs:
            r=json.loads((path/"run.json").read_text(encoding="utf8"))
            if (r["scenario"]!=name or r["digest"]!=bench17.digest(bench17.DUST)
                    or r["desktop"]!="isolated-legacy"):
                raise ValueError("unexpected context")
            trial=r["variant"]!="original"
            arms[int(trial)].append(r["samples"][-1])
            if trial:
                log=(path/"events.csv").read_text(encoding="utf8")
                flags.append(activation(name,log))
        if bench17.compare(runs,out/group):
            raise ValueError("invalid or excluded pair in "+name)
        left,right=[median(s["seconds"] for s in a) for a in arms]
        cpu=[median(s["cycles"] for s in a)/1e9 for a in arms]
        ratio=left/right
        note="проверка пройдена" if all(flags) else "нет подтверждения полного применения"
        summaries.append([group,len(flags),left,right,round(ratio,4),*cpu,all(flags)])
        table.append(f'<tr><th><a href="{html.escape(group)}/index.html">{caption}</a></th>'
                     f'<td>{len(flags)}</td><td>{left:.3f}</td><td>{right:.3f}</td>'
                     f'<td class="{"faster" if ratio>=1 else "slower"}">×{ratio:.2f}</td>'
                     f'<td>{cpu[0]:.2f} → {cpu[1]:.2f}</td><td>{note}</td></tr>')
    with (out/"priority.csv").open("w",encoding="utf8",newline="") as f:
        writer=csv.writer(f,lineterminator="\n")
        writer.writerow(["scenario","pairs","stock_s","trial_s","speedup","stock_Gcycles","trial_Gcycles","activation"])
        writer.writerows(summaries)
    page="""<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>SC2 Editor Acceleration · Проверка первого открытия</title>
<style>body{background:#f4f6fb;color:#142841;font:16px/1.55 Segoe UI,sans-serif;max-width:1130px;margin:5% auto;padding:0 20px}
h1{font-size:clamp(28px,4vw,43px);margin:8px 0} header{letter-spacing:1px;color:#405c79}
h2{font-size:21px;margin:32px 0 6px}table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums;background:white}
td,th{padding:10px;text-align:right;border-bottom:1px solid #dfe4ea}thead{background:#193651;color:white}
th:first-child,td:last-child{text-align:left}.faster{color:#087454}.slower{color:#a73524}a{color:#195baa}
div{overflow:auto}p{max-width:92ch}.status{border-left:4px solid #b56226;padding-left:14px}</style>
<header>SC2 EDITOR ACCELERATION　/　98745　/　V17 PREVIEW</header>
<h1>Первое открытие до выбора элемента</h1>
<p class="status">Выпуск Stable не подтверждён. Для каждого окна нужен выигрыш ×2 по трём картам. Здесь показаны отдельные эксперименты на Dustline Junction. По ссылкам доступны данные для каждого окна.</p>
<div><table><thead><tr><th>Окно</th><th>Пар</th><th>Оригинал, с</th><th>Опыт, с</th><th>Ускорение</th>
<th>Поток UI, млрд циклов</th><th>Подключение</th></tr></thead><tbody>"""+"".join(table)+"""</tbody></table></div>
<p>Приведены медианы. Строка «UI · контроль» относится к другой версии DLL и не входит в первые три пары UI. Фоновая нагрузка на этом шаге различалась (19,7% и 2,8%). Один замер чувствителен к нагрузке. Циклы главного потока зависят от частоты процессора.
Время открытия Data перед Actors и Models показано в деталях. Время запуска до Text измерено до подключения расширения.</p>
<h2>Как измеряли</h2><p>Для каждого запуска открывалась новая копия карты в новом процессе на изолированном рабочем столе со штатным D3D9. Кэш ОС не сбрасывался. От команды меню до выбора строки и появления свойств либо до раскрытия и выбора узла. Проверены размеры и выборочные подписи элементов. Вывод кадра на монитор и физический ввод на этом этапе не измерялись.</p>
<h2>Что менялось</h2><p>В UI отложено создание скрытых ветвей. В Triggers применён отдельный эксперимент с тем же подходом. В Data проверялись повторные записи подписей и запросы геометрии. Подключение подтверждает регистрацию обработчика. Экономия времени оценивается отдельно. Опыты с разными DLL не складываются.</p>
<p>Нагрузка других процессов выше 25%, ETW и диагностическая сверка исключены из таблицы. <a href="priority.csv">Сводка CSV</a></p></html>"""
    if (out/"cutmap/index.html").is_file():
        page=page.replace("</h1>",'</h1><p><a href="cutmap/index.html">Карта, Cutscenes и Models →</a></p>',1)
    (out/"index.html").write_text(page,encoding="utf8")


if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("root",type=Path)
    p.add_argument("manifest",type=Path)
    opts=p.parse_args()
    render(opts.root,opts.manifest)
