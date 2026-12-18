"""Build the self-contained comparison page from the paired release evidence."""
import csv
import json
from pathlib import Path
from evidence16 import WINDOWS, ACTIONS

folder = Path(__file__).parent / "evidence-v16"
experiments = ("normal", "light", "trees")
labels = WINDOWS + ACTIONS
datasets = []
for experiment in experiments:
    with (folder/(experiment+".csv")).open(encoding="utf-8",newline="") as file:
        rows = list(csv.DictReader(file))
    series = []
    for name in labels:
        subset = [r for r in rows if r["action"]==name]
        if [r["pair"] for r in subset] != ["1","2"]:
            raise ValueError(f"{experiment} {name} has incomplete pairs")
        series.append([[float(r[arm+metric]) / (1e9 if metric=="Cycles" else 1)
                        for metric in ("Ready","Reply","Cycles") for arm in ("plain","accelerated")]
                       for r in subset])
    datasets.append(series)

with (folder/"jump.csv").open(encoding="utf-8",newline="") as file:
    rows=list(csv.DictReader(file))
if [r["mode"] for r in rows]!=["filter","jump","jump","filter"]:
    raise ValueError("Missing or out-of-order Data runs")
jump=[[[float(r[key]) for r in rows if r["pair"]==pair and r["mode"]==mode][0]
       for key in ("resultsSeconds","fieldsSeconds") for mode in ("filter","jump")]
      for pair in ("1","2")]

html = """<!doctype html>
<html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>SC2 Editor · Сравнение V16</title>
<style>
*{box-sizing:border-box}
body{margin:0;background:#f4f6fb;color:#142945;font:15px/1.5 "Segoe UI",sans-serif;font-variant-numeric:tabular-nums}
main{width:min(1060px,96%);margin:38px auto 60px}
header{margin:22px 4px}small,footer,.hint{color:#516682}
header small{letter-spacing:.11em;font-weight:650}
h1{font-size:clamp(24px,4vw,36px);line-height:1.13;margin:9px 0}
p{margin:8px 0}
nav,.card{background:white;border:1px solid #dfe4ef;border-radius:12px;padding:18px;margin:12px 0}
nav{display:flex;flex-wrap:wrap;gap:14px}
label{font-weight:600;flex:auto;font-size:13px}
select{display:block;width:100%;margin-top:5px;font:inherit;color:#253c5c;border:1px solid #c9d2e0;background:white;padding:8px;border-radius:6px}
.card{overflow:auto}table{width:100%;border-collapse:collapse;min-width:620px}
th,td{text-align:right;padding:10px 8px;border-bottom:1px solid #e8ecf3;white-space:nowrap}
th{font-size:13px;color:#516682}th:first-child,td:first-child{text-align:left}
tr:last-child td{border:0}tbody tr:nth-child(4),tbody tr:nth-child(8){border-top:2px solid #c9d2e0}
tbody tr:hover{background:#f5f8ff}td:first-child{font-weight:600}
.bar{width:36%}i{display:block;height:6px;background:#a6b3ca;margin:3px 0;border-radius:2px}
i+i{background:#3968ce}.good{color:#006850}.bad{color:#a03920}
em{display:inline-block;width:10px;height:10px;background:#a6b3ca;margin:0 6px 0 15px;border-radius:2px}
em+em{background:#3968ce}footer{font-size:14px;margin:15px 3px}
</style>
<main><header><small>SC2 EDITOR ACCELERATION · 5.0.17.98745 X64</small>
<h1>Первое открытие окон и работа в Data</h1>
<p>Штатный редактор и V16 на одной копии Dustline Junction. По две пары запусков в каждой серии.</p></header>
<section class="card">
<h2 style="margin:0">Data · Быстрый переход к объекту</h2>
<p>Ctrl + правый щелчок по строке поиска в Data. Введите часть имени и нажмите Enter. В исходном редакторе используется обычный фильтр.</p>
<table><thead><tr><th>От начала поиска</th><th>Фильтр, с</th><th>Переход, с</th><th>Разница</th><th>Выиграно пар</th></tr></thead><tbody id="quick"></tbody></table>
<p class="hint">Отдельная серия V16 Jump с обычным приоритетом процесса. Ниже можно переключить пару. Два других переключателя относятся только к таблице окон. Время включает открытие диалога, запрос Marine передан целиком. В обоих вариантах проверены выбор одного и того же объекта и 199 полей по количеству и выборке подписей. Переход оставляет все 1 097 строк на месте.</p>
</section>
<h2>Открытие окон и штатный фильтр · V16 до добавления перехода</h2>
<nav>
<label>Серия<select id="series">
<option>V16 · обычный приоритет</option>
<option>V16 · пониженный приоритет Toolkit</option>
<option>Эксперимент с дополнительными кэшами</option></select></label>
<label>Измерение<select id="metric"><option>До проверки содержимого, с</option><option>Первый ответ окна, с</option><option>Циклы потока UI, млрд</option></select></label>
<label>Запуски<select id="pair"><option>Медиана</option><option>Первая пара</option><option>Вторая пара</option></select></label>
</nav>
<div class="card"><p class="hint" id="context"></p>
<table><thead><tr><th>Действие</th><th>Исходный</th><th>V16</th><th>Изменение</th><th class="bar">Общий масштаб</th><th>Быстрее</th></tr></thead><tbody id="results"></tbody></table>
<p class="hint" id="legend"></p></div>
<footer>
<p>После запуска Text испытание открывает Triggers, UI и Data через меню. В деревьях проверяется путь и выбор, в списках сверяются подписи в начале, середине и конце. В Data измеряется смена категорий, фильтр, выбор объекта и переход в XML без правки.</p>
<p>Проверки выполнялись в изолированных экземплярах установленного редактора с Vulkan. В фоновом режиме работали другие программы. Две пары не дают надёжной оценки ускорения. Время запуска и загрузки карты сюда не входит. Частота кадров, сохранение и применение изменённого XML здесь не измерялись.</p></footer>
</main><script>
const datasets=DATASETS;
const quick=QUICK_DATA;
const labels=['Triggers','UI','Data','Actors','Effects','Abilities','Units','Поиск Marine','Очистка поиска','Поля объекта','Открытие XML','Возврат в таблицу'];
const get=id=>document.getElementById(id);
function render(){
 const s=get('series').selectedIndex,m=get('metric').selectedIndex,p=get('pair').selectedIndex;
 const items=datasets[s].slice(0,m===1?3:12).map((both,i)=>{
  const pairs=p?[both[p-1]]:both;
  const avg=j=>pairs.reduce((a,x)=>a+x[m*2+j],0)/pairs.length;
  const a=avg(0),b=avg(1);
  return [labels[i],a,b,100*(b-a)/a,pairs.filter(x=>x[2*m+1]<x[2*m]).length+'/'+pairs.length];
 });
 const max=Math.max(...items.flatMap(x=>[x[1],x[2]]));
 const fmt=v=>v.toFixed(3).replace('.',',');
 const q=p?[quick[p-1]]:quick;
 get('quick').innerHTML=['Шесть совпадений','Выбран объект и загружены поля'].map((name,i)=>{
  const avg=j=>q.reduce((total,row)=>total+row[i*2+j],0)/q.length;
  const a=avg(0),b=avg(1),d=100*(b-a)/a;
  const wins=q.filter(row=>row[2*i+1]<row[2*i]).length;
  return '<tr><td>'+name+'</td><td>'+fmt(a)+'</td><td>'+fmt(b)+'</td><td class="'+(d<0?'good':'bad')+'">'+(d>0?'+':'')+d.toFixed(1).replace('.',',')+'%</td><td>'+wins+'/'+q.length+'</td></tr>';
 }).join('');
 const bar=v=>'<i style="width:'+100*v/max+'%"></i>';
 get('results').innerHTML=items.map(([name,a,b,d,w])=>'<tr><td>'+name+'</td><td>'+fmt(a)+'</td><td>'+fmt(b)+'</td><td class="'+(d<0?'good':'bad')+'">'+(d>0?'+':'')+d.toFixed(1).replace('.',',')+'%</td><td class="bar">'+bar(a)+bar(b)+'</td><td>'+w+'</td></tr>').join('');
 get('context').textContent=['Оба экземпляра работают с обычным приоритетом процесса после загрузки Text.','Стандартный режим Toolkit. В первой паре загрузка Text заняла 47,8 и 113,3 с до подключения DLL.','Проверка кэшей деревьев и дублирующихся записей текста. В сборке V16 они выключены по умолчанию.'][s];
 get('legend').textContent='Верхняя полоса — исходный редактор, нижняя — V16. Отрицательный процент означает снижение '+(m===2?'числа циклов.':'времени.')+' Последний столбец показывает число выигранных пар.';
}
document.querySelectorAll('select').forEach(x=>x.onchange=render);render();
</script></html>"""
(folder/"index.html").write_text(html.replace("QUICK_DATA",json.dumps(jump,allow_nan=False)).replace("DATASETS",json.dumps(datasets,allow_nan=False)),encoding="utf-8")
