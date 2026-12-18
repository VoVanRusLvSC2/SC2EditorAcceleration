"""Audit seven alternating pairs and produce the V9 tables, including failures."""
from pathlib import Path
import math,csv,statistics as st,collections
HERE=Path(__file__).resolve().parent
RAW=HERE/"evidence-v9"
LABELS={
"grids":"Обработка сообщений пяти таблиц Data",
"hot":"Последняя измеренная строка Data",
"capacity":"Измерения ширины для 3 000 разных подписей",
"eviction":"Вытеснение части кэша Data",
"widthreserve":"Резервирование памяти для ширины текста",
"path":"Разрешение полных путей UI и Triggers",
"roots":"Повторное перечисление корневых узлов",
"scratch":"Повторное использование буфера видимых подписей",
"build":"Построение дерева",
"sort":"Сортировка ветвей",
"expand":"Повторная подготовка двух раскрытых ветвей",
"batch":"Группировка перерисовок тестового дерева",
"palette":"Построение скрытой палитры Terrain",
"reveal":"Раскрытие палитры Terrain",
"clear":"Фоновое освобождение старого каталога",
"list":"Заполнение скрытого списка Cutscenes",
"append":"Создание строки на месте",
"reserve":"Резерв памяти списка без заданного размера",
"filter":"Удаление строк до остатка 169",
"show":"Показ до 2 000 отложенных строк",
"pool":"Создание 6 индексов из общего набора строк",
"prepare_parallel":"Построение отдельных индексов в 3 потоках",
"narrow":"Уточнение предыдущего запроса, один поток",
"longest":"Проверка длинного слова первым, один поток",
"cancel":"Заранее отменённый запрос против полного сканирования",
"stamp":"Проверка состояния файла",
"preread_total":"Дополнительное чтение EXE до сверки SHA-256",
"early_io":"Два независимых чтения архива, последовательно и параллельно",
"dispatch":"Ввод до публикации выдачи, медиана 10 запросов",
"xml_Catalog":"Только идентификаторы Data",
"xml_Desc":"Только имена UI",
"xml_TriggerData":"Только идентификаторы Triggers",
"row_reuse":"Обновление 8 наборов строк Tk",
"typing_tk":"Ввод до выдачи, суммарно 11 запросов",
"real_typed":"Поиск при уточнении, 4 вызова DLL",
"real_multi":"Поиск по нескольким словам, 3 вызова DLL",
"real_group":"Уточнение внутри группы на половине строк",
}
for n in (1,2,4,8,16):LABELS["threads"+str(n)]=f"1 поток против лимита {n}"
for name in ("DangerZone","DustlineJunction"):
    LABELS["saved_"+name]="Индекс из сохранённого кэша "+name
    LABELS["read_"+name]="Чтение копии при отложенной и ранней индексации "+name
    LABELS["index_"+name]="Готовность поиска при отложенной и ранней индексации "+name
SECTIONS=[
("release","Нативные элементы Windows, итоговая версия против V8"),
("typing2","Обновление результатов поиска, итоговая версия против V8"),
("dispatch2","Последний запрос после отмены предыдущего, итоговая версия против V8"),
("combined3","Поиск с настройками по умолчанию, итоговый алгоритм против V8"),
("saved","Сохранённые индексы и порядок фоновой работы"),
("controls","Отдельные эксперименты с элементами управления"),
("roots","Отдельный эксперимент с корневыми узлами"),
("rows","Повторное использование строк таблицы"),
("paired","Отдельные эксперименты с поиском, запуском и задержкой таймера"),
("xml","Прототип извлечения идентификаторов XML"),
("typing","Обновление строк без ускоренной доставки"),
("combined","Отвергнутый вариант с блоками по 16 384"),
("combined2","Промежуточный вариант с блоками по 65 536"),
("final","Повторная проверка нативных элементов до правки сброса кэша текста"),
]
def read_pairs(path):
    groups=collections.defaultdict(list)
    with path.open(encoding='utf8') as f:
        for record in csv.DictReader(f):
            groups[record['op'],int(record['n'])].append(record)
    assert groups,path
    for (op,n),rows in groups.items():
        assert len(rows)==14,(op,n,len(rows))
        assert [(int(r['pair']),int(r['arm'])) for r in rows]==[(i,i%2^j) for i in range(7) for j in (0,1)],(op,n)
        a,b=[[r for r in rows if int(r["arm"])==arm] for arm in (0,1)]
        def stat(group,k,f=st.median):
            return f([float(r[k]) for r in group]) if k in group[0] else None
        a_ms,b_ms=[[float(r["ms"]) for r in group] for group in (a,b)]
        assert all(math.isfinite(x) and x>0 for x in a_ms+b_ms)
        effects=[100*(1-y/x) for x,y in zip(a_ms,b_ms)]
        gain=st.median(effects)
        wins=sum(x>0 for x in effects)
        summary=dict(series=path.stem,op=op,label=LABELS[op],n=n,pairs=7,wins=wins,
                     saving_pct=round(gain,3),threshold=int(wins>=5 and gain>=5))
        for tag,group in [('A',a),('B',b)]:
            summary[tag+'_ms']=stat(group,'ms')
            summary[tag+'_p95_ms']=stat(group,'ms',max)
            summary[tag+'_sampled_bytes']=int(stat(group,'private',max)) or None
            summary[tag+'_delta_bytes']=int(stat(group,'delta')) if summary[tag+'_sampled_bytes'] else None
            for key in ('allocations','bytes','visits','hits','misses'):
                summary[tag+'_'+key]=stat(group,key)
        yield summary
def generate():
    lines=["# Подробные измерения V9","",
           "В первых четырёх разделах A обозначает V8, B обозначает V9. В следующих разделах A и B обозначают варианты одного эксперимента. Для сохранённого индекса сравниваются версии, для порядка запуска сравниваются отложенное и раннее чтение. В блоках поиска размером считается длина исходного списка, в тесте двух чтений указан размер файла в байтах.","",
           "Время приведено в миллисекундах. Сначала указана медиана, затем P95 по ближайшему рангу. При семи парах P95 равен максимальному наблюдению в этой серии. Экономия вычислена как медиана семи отдельных относительных разниц. Минус означает замедление. Порог требует хотя бы 5% и пяти побед из семи. Прохождение порога на имитации само по себе не означает включение в релиз.","",
           "Память указана в МиБ. Для C++ использован максимум снимков PrivateUsage после измеряемой операции, для Python использован Working Set. Это измерения процесса, в которые входит тестовый стенд. Прочерк означает отсутствие данных. Числа нельзя трактовать как максимум памяти самого редактора. [Сводка с выделениями памяти и обращениями к кэшу](V9_RESULTS.csv).",""]
    all_rows=[]
    for base,title in SECTIONS:
        path=RAW/(base+".csv")
        lines.extend(["## "+title,"",f"[Исходные пары](evidence-v9/{path.name})","",
           "| Операция | Размер | A, мед. / P95 | B, мед. / P95 | Экономия | Побед | Память A / B | Порог |",
           "|---|---:|---:|---:|---:|---:|---:|:---:|"])
        for r in read_pairs(path):
            all_rows.append(r)
            pair=lambda x:f"{r[x+'_ms']:.3f} / {r[x+'_p95_ms']:.3f}"
            mem=lambda x:f"{r[x+'_sampled_bytes']/2**20:.1f}" if r[x+'_sampled_bytes'] else '—'
            lines.append(f"| {r['label']} | {r['n']} | {pair('A')} | {pair('B')} | {r['saving_pct']:+.1f}% | {r['wins']}/7 | {mem('A')} / {mem('B')} | {'да' if r['threshold'] else 'нет'} |")
        lines.append("")
    with (HERE/"V9_RESULTS.csv").open("w",encoding="utf-8-sig",newline="") as out:
        writer=csv.DictWriter(out,fieldnames=all_rows[0].keys());writer.writeheader()
        writer.writerows(all_rows)
    (HERE/"V9_TABLES_RU.md").write_text("\n".join(lines),"utf8",newline="\n")
    print(len(all_rows),"series",len(all_rows)*7,"pairs",len(set(r['op'] for r in all_rows)),"operation labels")
if __name__=="__main__":generate()
