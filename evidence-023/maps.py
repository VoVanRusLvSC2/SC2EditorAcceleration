"""Aggregate independent matched observations without accepting a one-pair release."""
from pathlib import Path
import csv, sys, statistics, hashlib

root=Path(sys.argv[1])
maps=['Dustline','Nightfall','DangerZone']
priority=['Data','Actors','Models','UI','Triggers']
obs={}
matrix=[]
workers=[]
seen=set()
hashes=set()
lines=['# 0.23 Preview · fast23, три карты', '',
    'Original и Experimental, Toolkit legacy, 98745, восемь работников. Для каждой пары два отдельных изолированных процесса. На Nightfall первой запущена DLL, на остальных картах первым запущен Original. Одна последовательность на конфигурацию. Кэш Windows между запусками не очищался. Старт включает карту и Text до подключения расширения.', '',
    'Знак минус означает сокращение ожидания. ЦП редактора и всей системы дан в процентах общей мощности. Звёздочка означает пик внешней нагрузки выше 25% хотя бы у одного варианта. Прочерк в строке ЦП запуска означает, что измеритель подключён поздно.', '']
def meta(folder):
    with (folder/'session.csv').open(encoding='utf-8-sig') as file:
        data={row[0]:','.join(row[1:]) for row in csv.reader(file) if len(row)>=2}
    with (folder/'Seed.SC2Map').open('rb') as f:
        h=hashlib.sha256()
        for block in iter(lambda:f.read(1024*1024),b''): h.update(block)
    if h.hexdigest()!=data['map_sha256'] or data['isolated']!='1': raise ValueError(folder)
    return data
def f(v): return ('%.3f'%v).replace('.',',')
for name in maps:
    folder=root/name
    a=meta(folder/'original')
    seen.add(a['map_sha256'])
    if not (folder/'candidate'/'session.csv').exists():
        if a.get('complete')!='0' or not a.get('error'): raise ValueError(name)
        lines+=['## '+name,'','Original завершился до сравнения. '+a['error']+'. Результат исключён.','']
        continue
    b=meta(folder/'candidate')
    if a['workers']!='0' or b['workers']!='8' or 'fast23' not in b['features'].split(): raise ValueError(name)
    if a['map_sha256']!=b['map_sha256'] or a['runner_sha256']!=b['runner_sha256']: raise ValueError(name)
    hashes.add((a['runner_sha256'],b['dll_sha256']))
    with (folder/'report.csv').open(encoding='utf-8-sig') as file:
        rows=list(csv.DictReader(file))
    lines+=['## '+name,'','|Действие|Original, с|fast23, с|Δ времени|ЦП процесса|ЦП системы|Образец|',
            '|---|---:|---:|---:|---:|---:|---|']
    pair={}
    for row in rows:
        k=row['action']
        if k in pair: raise ValueError('Duplicate action: '+k)
        x,y=float(row['original_s']),float(row['preview_s'])
        bad=max(float(row[p+'_external_pct']) for p in ['original','preview'])>25
        ok=row['sample_match']=='1'
        def cpu(kind):
            if k=='Text':return '—'
            return ' → '.join('%.2f'%float(data['mean_'+kind+'_pct_'+k]) for data in (a,b))
        lines.append('|%s%s|%s|%s|%+.1f%%|%s|%s|%s|'%(k,' ∗' if bad else '',f(x),f(y),100*(y/x-1),cpu('editor'),cpu('system'),'да' if ok else 'нет'))
        matrix.append([name,k,x,y,round(100*(y/x-1),2),ok,bad,cpu('editor'),cpu('system')])
        pair[k]=(x,y,ok and not bad)
        if k in priority:
            workers.append([name,k]+[b.get('open22_'+v+'_'+k,'') for v in ['applied','used','offered','peak','packed','selection','indexed','reused']])
    if not all(k in pair for k in priority):raise ValueError('Missing priority action: '+name)
    x,y=[sum(pair[k][j] for k in priority) for j in [0,1]]
    lines+=['|Сумма пяти|%s|%s|%+.1f%%|—|—|—|'%(f(x),f(y),100*(y/x-1)),'']
    pair['total']=(x,y,all(pair[k][2] for k in priority))
    obs[name]=pair
    print(name,len(rows),'match',sum(r['sample_match']=='1' for r in rows),'five',x,y,'viewport',a.get('terrain_viewport_s'),b.get('terrain_viewport_s'))
if len(seen)!=3 or len(hashes)!=1: raise ValueError('Fixtures or binaries')
lines+=['## Сравнение по картам','','Медиана трёх отношений времени кандидата к оригиналу. При недостатке данных прочерк. Диагностическая медиана включает замеры с повышенной нагрузкой.','','|Сценарий|Медиана Δ|Пар в пределах нагрузки с совпадением данных|','|---|---:|---:|']
for k in priority+['total','Cutscenes']:
    group=[data[k] for data in obs.values() if k in data]
    ratio=statistics.median(y/x for x,y,_ in group) if len(group)==3 else None
    good=sum(z for _,_,z in group)
    print(k,[round(100*(y/x-1),1) for x,y,_ in group],good,ratio)
    lines.append('|%s|%s|%d/3|'%(k,('%+.1f%%'%(100*(ratio-1))) if ratio else '—',good))
lines+=['','Статус Preview. Для проверки отсутствия замедлений и оценки p95 одной пары недостаточно. Графическая область Terrain учитывается отдельно от рабочего выбора в палитре.','']
# Keep observations taken from the graphics logs separate from reusable calculations.
if next(iter(hashes))[1]=='bb1dfe5928d8cd582628febb489514c53f413fca5c80fa24db7a207cb1fc893f' and set(obs)=={'Dustline','Nightfall'}:
    lines+=['## Ограничения серии 20 декабря 2026','',
    'Пять окон открывались последовательно в одном процессе для каждого варианта. Actors и Models открывались после Data. Контрольные образцы совпали во всех десяти сравнениях. Полная идентичность документов этим не доказана. Оба замера Data и UI превышали лимит внешней нагрузки у одного из участников. Запуск Text завершался до подключения DLL.',
    '',
    'В Actors и Models пул отдал 52 и 79 блоков на Dustline, 57 и 95 на Nightfall. Все они использованы. Пик от шести до восьми работников. В Data потреблённых блоков нет. Для UI и Triggers счётчики повторных обращений к подписям приведены отдельно в workers.csv. Доля CPU процесса на пяти окнах составила 0,26–3,33% общей мощности по интервалам. Проверять дальше стоит время ожидания сообщений и синхронизации до готовности контролов.',
    '',
    'Terrain на Dustline показал отзывчивую область 1315×886 за 3,118 → 1,526 с. Тест нашёл две команды Units. Выбор объекта и обновление предпросмотра в паре не подтверждены. После замеров у кандидата отдельно обнаружен список 337 на 713 строк на Dustline и 1177 на Nightfall. Обновлённый стенд проверяет прямую команду слоя и выбор объекта. Проверка меню прошла автономно.',
    '',
    'Nightfall Original завершился в Cutscenes. Журнал содержит 218 ошибок TestCooperativeLevel с кодом 88760868. Причина завершения не установлена. Для кандидата Cutscenes без пары, время 16,734 с. На Danger Zone штатный редактор завершился при загрузке данных карты. Сравнение остановлено.',
    '',
    'Проверенная в редакторе DLL pilot2 SHA-256 '+next(iter(hashes))[1]+'. После замеров в fast23 введён порог снимка 2048 строк. На Nightfall старый вариант собирал 1599 строк Units без повторного использования. Новая DLL terrain-lab прошла автономные проверки. Её время в редакторе ещё не измерено. Auto оставлен без изменений.','']
for suffix,header,rows in [
    ('matrix','map scenario original_s candidate_s delta_pct match external_above_25 editor_pct system_pct',matrix),
    ('workers','map scenario applied used offered peak packed selection indexed reused',workers)]:
    with (root/(suffix+'.csv')).open('w',encoding='utf-8',newline='') as out:
        w=csv.writer(out,lineterminator='\n');w.writerow(header.split());w.writerows(rows)
(root/'MAPS_RU.md').write_bytes(('\n'.join(lines)).encode())
