"""Summarize one Toolkit pair. Run bench023 walk-report and compare_rebuild.py first."""
import csv
from pathlib import Path
import sys

root=Path(sys.argv[1])
def table(path):
    with (root/path).open(encoding='utf-8-sig') as f:
        return list(csv.DictReader(f))

def meta(arm):
    with (root/arm/'session.csv').open(encoding='utf-8-sig') as f:
        return dict(csv.reader(f))

a,b=meta('original'),meta('candidate')
if a['version']!='0.23' or b['version']!='0.23' or not {'grid23','scene23','tree22','archive'} <= set(b['features'].split()):
    raise ValueError('Unexpected mode')
rows=table('comparison.csv')
checks=table('report.csv')
if not checks or [r['action'] for r in checks]!=[r['action'] for r in rows[:-3]]:
    raise ValueError('Non-matching route')
main={'Data','Actors','Models','UI','Triggers'}
clean=[]
lines=['# 0.23 Preview · Dustline Junction, 20.12.2026','',
       'Одна последовательная пара в Toolkit, сборка 98745, legacy. Original → Experimental на восьми работниках. Два изолированных процесса. Системный файловый кэш не очищался. Запуск включает загрузку карты до Text. Суммы исключают промежутки между действиями. ЦП в процентах всей системы, сначала оригинал, затем DLL. На коротких интервалах дискретность системного учёта даёт нули.','',
       '|Операция|Оригинал, с|0.23, с|Δ времени|ЦП редактора, %|ЦП системы, %|Ограничения|',
       '|---|---:|---:|---:|---:|---:|---|']
def fmt(v):
    return v.replace('.',',')
for i,r in enumerate(rows):
    flags=[]
    if i<len(checks):
        c=checks[i]
        if c['sample_match']!='1' or r['match']!='1': flags.append('разные образцы')
        if r['load_ok']!='1': flags.append('внешний пик >25%')
        if c['proof']=='asset_tree_hidden_list': flags.append('скрытый список')
        if c['action']=='Text': flags.append('неполный ЦП')
        if not flags:clean.append(r)
    def cpu(k):
        return fmt(r[k+'_A']+' → '+r[k+'_B']) if r[k+'_A'] else '—'
    lines.append('|'+ '|'.join([r['action'],fmt(r['original_s']),fmt(r['candidate_s']),fmt(r['delta_pct'])+'%',cpu('editor'),cpu('system'),', '.join(flags)])+'|')
lines+=['','## Контроль измерений','',
        'Отзывчивая область Terrain (GfxViewClass 19, WM_NULL и DwmFlush), с — '+a.get('terrain_viewport_s','—')+' → '+b.get('terrain_viewport_s','—')+'. Это отдельный показатель. Он не подтверждает готовность палитры или первого кадра.',
        '', 'От старта до конца последней общей операции, с — '+checks[-1]['original_elapsed_s']+' → '+checks[-1]['preview_elapsed_s']+'.',
        '', 'Совпадение образцов — '+str(sum(c['sample_match']=='1' for c in checks))+' из '+str(len(checks))+'.',
        '', 'Операции с полными показателями, совпавшими образцами и пиками внешней нагрузки до 25% — '+', '.join(r['action'] for r in clean)+'.',
        '', 'Сумма длительностей Data, Actors, Models, UI и Triggers обозначена priority. after_start исключает запуск. including_start включает его. Один проход не позволяет оценить p95 и подтвердить выпуск.']
print('clean',len(clean),'priority clean',main.intersection(r['action'] for r in clean))
print('slower',[(r['action'],r['delta_pct']) for r in rows[:-3] if float(r['delta_pct'])>0])
print('viewport',a.get('terrain_viewport_s'),b.get('terrain_viewport_s'))
lines += ['', (Path(__file__).parent/'NOTES_RU.md').read_text(encoding='utf-8').rstrip()]
(root/'PAIR_RU.md').write_bytes(('\n'.join(lines)+'\n').encode())
