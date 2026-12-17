"""Build the local P279 pilot overview from scored tables, without exposing raw traces."""
import csv
import html
from pathlib import Path
from acceleration17 import HOME

LABELS={"search":"Фильтр Marine","clear":"Очистка фильтра","fields":"Поля объекта",
        "Table View":"Из XML в таблицу","XML View":"К XML","Browse":"Console → browse"}
def read(path):
    with path.open(encoding="utf-8-sig",newline="") as stream:
        return {r[0]:r for r in list(csv.reader(stream))[1:]}


def main():
    report=HOME/"report"
    modules=read(report/"through/compare.csv")
    browse=read(report/"archive/compare.csv")
    repeated=read(report/"reopen/compare.csv")
    if len(modules)<20 or "Browse" not in browse:
        raise ValueError("Missing pilot data")
    def num(x,digits=2):return f"{float(x):.{digits}f}".replace(".",",")
    def show(row):
        name=html.escape(LABELS.get(row[0],row[0])).replace("Reopen ","Повторно · ")
        x,y,delta=map(float,row[3:6])
        rate="+" if delta>0 else ""
        kind="slow" if delta>0 else "fast"
        return f"""<div class="row {kind}">
        <div><b>{name}</b><small>{row[9]} из {row[2]} быстрее</small></div>
        <div><span class="old" style="width:{x/max(x,y)*100:.2f}%"></span>
        <span style="width:{y/max(x,y)*100:.2f}%"></span></div>
        <div class="value">{num(x)} → <b>{num(y)} с</b></div>
        <strong>{rate}{num(delta,1)}%</strong></div>"""
    main_rows=[browse["Browse"]]+[modules[n] for n in ("Cutscenes","Triggers","UI","Data","Import","AI","Overview Manager")]
    data_rows=[r for k,r in modules.items() if r[1]=="data-action"]
    doc="""<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>SC2 Editor Acceleration · V17 Preview</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#f2f5f8;color:#162d43;font:16px/1.5 "Segoe UI",sans-serif}
header{background:#102e47;color:white;padding:36px 0 42px}main,section{max-width:950px;margin:auto;padding:0 24px}
h1{font-size:clamp(28px,5vw,40px);font-weight:600;letter-spacing:-1px;margin:12px 0}
header b{font-size:13px;color:#75decf;letter-spacing:2px}header p{max-width:740px;color:#dfebf6;margin:0}
h2{font-weight:600;font-size:23px;margin:28px 0 8px}article{background:white;border:1px solid #dde4eb;border-radius:12px;overflow:hidden}
.row{display:grid;grid-template-columns:1.5fr 2fr 1.65fr 0.75fr;align-items:center;padding:11px 20px;gap:14px;border-bottom:1px solid #edf1f4}
.row:last-child{border:0}.value,strong{text-align:right;font-variant-numeric:tabular-nums}strong{color:var(--ink)}b{font-weight:600}
small{display:block;color:#567084;font-size:13px}span{display:block;background:var(--ink);height:8px;border-radius:2px}
.old{background:#8c9fb4;margin-bottom:4px}.fast{--ink:#057861}.slow{--ink:#b2432b}
p{margin:8px 0 15px}a{color:#154f86}details{margin-top:22px}summary{cursor:pointer;color:#154f86;font-weight:600;padding:10px 0}
footer{padding:10px 0 40px;color:#38536c}nav{display:flex;flex-wrap:wrap;gap:16px;margin:20px 0}
@media(max-width:670px){.row{grid-template-columns:1.35fr 1.55fr .75fr;font-size:14px;padding:10px;gap:5px}.row div:nth-child(2){display:none}}
</style>
<header><section><b>V17 PREVIEW &nbsp; / &nbsp; 5.0.17.98745</b><h1>Сколько времени заняло открытие</h1>
<p>Пробы на изолированном рабочем столе с Vulkan. Редактор открывал настоящие окна.
Для Triggers, UI, Cutscenes и Browse проверен выбор узла. Для Data проверены подписи списка.
Физическая отрисовка на основном экране ещё не измерена.</p></section></header>
<main><h2>Первое открытие в сеансе</h2>
<p>Медиана в секундах. Сверху серым показан штатный редактор, снизу цветом — эксперимент.
Длина полос сравнима внутри каждой строки. Зелёный означает сокращение ожидания.</p><article>"""
    doc+="".join(map(show,main_rows))+"</article>"
    doc+=f"""<p>Для Browse использована Nightfall Evacuation. Подтверждён один путь в дереве из 109 084 узлов.
В конечной папке список файлов пуст. Остальные строки относятся к Dustline Junction.
Для Import, AI и Overview проверена стабильность контролов.
В серии Dustline включены экспериментальные кэши деревьев и таблиц. В серии Browse включена только опция архива.</p>
<h2>Сумма этапов на Dustline после Text до Cutscenes включительно</h2><article>{show(modules["Сумма после Text"])}</article>
<p>Две пары с одинаковыми контрольными данными до Cutscenes включительно.
Browse измерен отдельно. Terrain исключён из этой суммы в обеих парах. В одном из четырёх запусков
отсутствовало подтверждение одного дерева. Для FPS данных нет.</p>
<details open><summary>Категории Data, выбор объекта и XML</summary><article>{"".join(map(show,data_rows))}</article></details>
<p>XML переключали без правок. Изменение, проверка и сохранение карты не проверялись.
Штатный фильтр Marine и расширение Data Jump — разные команды.</p>
<h2>Закрытие и повторный вызов из меню</h2>
<p>Отдельная пара на Dustline Junction. Для этой проверки в V17 включены только «Каталог Cutscenes»
и «Фоновые пути ресурсов». После первого открытия стенд закрывал окно, ждал его уничтожения
и снова вызывал модуль. Время закрытия исключено. Показаны обе попытки в каждом процессе.</p>
<article>{"".join(show(r) for n,r in repeated.items() if n not in ("Text","Сумма после Text"))}</article>
<p><a href="reopen/index.html">Отдельное сравнение с повторными открытиями</a></p>
<h2>Границы измерений</h2><p>Библиотека подключалась после открытия Text.
Запуск, загрузка карты и её активация в сравнении не оцениваются.
Выборка мала. Ни один результат пока не разрешает включение в Auto.</p>
<nav><a href="through/index.html">Две пары до Cutscenes</a><a href="archive/index.html">Archive Browser</a>
<a href="prior16/index.html">Контроль V16</a><a href="danger/index.html">Danger Zone</a><a href="grid/index.html">Раннее подключение Data</a><a href="full/index.html">Проверка с Terrain</a><a href="tail/index.html">Отклонённый опыт Browse</a></nav>
<footer>Локальные измерения · Экспериментальные функции выключены в Auto</footer></main></html>"""
    (report/"index.html").write_text(doc,encoding="utf8")


if __name__=="__main__":
    main()
