"""Readable, local, content-free session report for the regular V13 launcher."""
import json
import os
from pathlib import Path


def summarize(events,marks):
    lines=["SC2 Editor Acceleration V16", "",
           "Время в мс. Отсчёт начинается с запуска. Метка окна появляется",
           "после обнаружения активного заголовка. Момент нажатия не измеряется.",
           "Первый ответ окна не доказывает готовность всех его панелей.", ""]
    reason=next((e.get("reason") for e in events if e["event"]=="compatibility"),"unknown")
    bound=any(e["event"]=="hook-registered" for e in events)
    lines.append("Проверка EXE — "+reason)
    lines.append("Регистрация расширения — "+("успешна" if bound else "не подтверждена"))
    lines.append("Модуль | с запуска до ответа | от обнаружения до ответа")
    for e in events:
        if e["event"]=="window-replied" and e["first"]:
            lines.append(f'{e["module"]} | {e["sinceLaunchMs"]} | {e["sinceSeenMs"]}')
    lines.extend(["","События расширения в порядке регистрации",
                  "Метки дерева 28 относятся к Triggers. 18 бывает у UI и Triggers.",
                  "Число строк отражает вставки к моменту события, включая повторы.",
                  "Время от первой метки расширения | событие | значение 1 | значение 2"])
    names={"tree-create":"создание дерева","tree-first-row":"первая вставка",
           "batch-begin":"начало пакета","batch-end":"конец пакета",
           "first-paint-start":"начало первой видимой отрисовки","asset-table":"таблица ресурсов",
           "asset-tree":"дерево ресурсов","asset-text":"обработка текста в скрытой таблице",
           "scene-count":"каталог / строки Win32",
           "scene-children":"создано при раскрытии / всего",
           "scene-topology":"структура / повторно использовано",
           "scene-eager":"полная загрузка дерева",
           "index-ready":"индекс готов (всего / изменено)",
           "index-build":"новая версия индекса","index-reuse":"повторное использование индекса",
           "command16-ready":"подключено меню",
           "command16":"команда / мс обработки в повышенном приоритете",
           "command16-nochange":"команда / мс обработки с исходным приоритетом",
           "opening16-profile":"тип дерева и позиция вставки",
           "opening16-attached":"дерево подключено (1 UI, 2 Triggers)",
           "opening16-read":"параметры / тексты из кэша",
           "opening16-links":"связи из кэша / быстрые вставки",
           "opening16-stop":"конец кэширования / узлы",
           "grid16-attached":"таблица объектов Data / до заполнения",
           "links16-attached":"связи дерева (1 UI, 2 Triggers)",
           "links16-reads":"ответы из кэша / чтения из дерева",
           "jump16-ready":"быстрый переход Data",
           "jump16-request":"запрос перехода",
           "jump16-snapshot":"строки в диалоге",
           "jump16-close":"подтверждение / код ошибки",
           "grid16-first":"Data при создании / повторы текста / проверки выделения",
           "grid16-first-rect":"Data при создании / повторные границы / перепроверки",
           "grid16-repeat":"пропущенные записи / запросы выделения",
           "grid16-rect":"границы строк из кэша / перепроверки текста",
           "data-widths":"кэш ширины колонок Data"}
    if not marks:
        lines.append("Нет подтверждённых событий контролов.")
    for tick,kind,control,rows in marks:
        lines.append(f"{tick-marks[0][0]} | {names.get(kind,kind)} | {control} | {rows}")
    return "\n".join(lines)+"\n"


def finish():
    if not os.getenv("SC2_V13_MARKS"):
        return
    try:
        path=Path(os.environ["SC2_V13_MARKS"])
        source=path.with_suffix(".jsonl")
        if str(source)!=os.getenv("SC2_ACCEL_LAUNCH_LOG"):
            return
        events=[]
        with source.open(encoding="utf8") as f:
            for line in f:
                e=json.loads(line)
                if e["event"] in ("window-replied","compatibility","hook-registered"):
                    events.append(e)
        marks=[]
        if path.is_file():
            for line in path.read_text("ascii").splitlines():
                tick,kind,control,rows=line.split(",")
                marks.append((int(tick),kind,int(control),int(rows)))
        path.with_suffix(".txt").write_text(summarize(events,marks),encoding="utf-8-sig")
    except (OSError,ValueError,TypeError,KeyError):
        pass
