"""Local read-only summary of launch17 observations. No map names or paths."""
import html
import json
from pathlib import Path
import re
from direct_open import FLAGS


def session(path):
    title=None
    replies=[]
    ended=registered=False
    for line in path.read_text(encoding="utf8",errors="replace").splitlines():
        try:
            event=json.loads(line)
        except ValueError:
            continue  # Ignore an incomplete last line during a launch.
        if not isinstance(event,dict):
            continue
        tag=event.get("event")
        if tag=="launch17":
            mode=event.get("mode")
            if mode not in ("Experimental","Auto","Original"):
                return ""
            title=mode
            if mode=="Experimental":
                flags=event.get("features",[])
                if isinstance(flags,list):
                    title+=" · "+", ".join(str(x) for x in flags)
        elif tag=="hook-registered":
            registered=True
        elif tag=="session-ended":
            ended=True
        elif tag=="window-replied":
            name=event.get("module")
            if not isinstance(name,str) or name not in (*FLAGS,"Console","Browse"):
                continue
            elapsed=event.get("sinceLaunchMs")
            seen=event.get("sinceSeenMs")
            if not all(type(v) is int and v>=0 for v in (elapsed,seen)) or elapsed<seen:
                continue
            label="первый" if event.get("first") is True else "повторный"
            replies.append(f"<tr><td>{name}</td><td>{label}</td><td>{elapsed:,}</td><td>{seen:,}</td></tr>".replace(","," "))
    if title is None:
        return ""
    tag="завершён" if ended else "нет отметки о завершении"
    if title.startswith("Experimental"):
        tag+=(" · подключение зарегистрировано" if registered else " · подключение не подтверждено")
    return (f"<article><h2>{html.escape(title)}</h2><p>{html.escape(path.stem)} · {tag}</p>"+
            ("<table><tr><th>Окно</th><th>Ответ</th><th>От запуска, мс</th><th>От обнаружения, мс</th></tr>"+
             "".join(replies)+"</table>" if replies else "<p>Ответов окон пока нет.</p>")+"</article>")


def render(home: Path):
    paths=sorted((home/"primary").glob("*.jsonl"),reverse=True)
    sections=[]
    for p in paths:
        if len(sections)>=20:
            break
        if not re.fullmatch(r"[0-9]{8}-[0-9]{6}-[0-9]+",p.stem) or p.is_symlink():
            continue
        try:
            if p.stat().st_size>8*1024*1024:
                continue
            body=session(p)
            if body:
                sections.append(body)
        except OSError:
            continue
    page="""<!doctype html><html lang="ru"><meta charset="utf-8"><title>V17 · Мои замеры</title>
<style>body{font:16px/1.5 Segoe UI,sans-serif;max-width:920px;margin:40px auto;background:#f2f6fa;color:#17233c}
article{background:white;padding:16px 26px;margin:16px 0}h2{font-size:19px;margin:0}p{color:#415670}
table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums}th,td{text-align:right;border-top:1px solid #dfe4ea;padding:7px}
th:first-child,td:first-child{text-align:left}</style><h1>Мои замеры · V17</h1>
<p>До 20 последних сеансов с включённой записью. Время от запуска включает работу утилиты и ваши паузы.
Время от обнаружения идёт от первого наблюдения активного окна до ответа на проверку.
Переключение между окнами тоже может дать повторный ответ.
Опрос пропускает часть ожидания до появления окна. Готовность содержимого и кадра требует отдельной проверки.
Регистрация подключения сама по себе не подтверждает срабатывание оптимизации.</p>"""
    page+="".join(sections) or "<p>Включите запись времени отклика в окне V17 перед запуском редактора.</p>"
    target=home/"report"/"primary.html"
    target.parent.mkdir(parents=True,exist_ok=True)
    target.write_text(page+"</html>",encoding="utf8")
    return target
