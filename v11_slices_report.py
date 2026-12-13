"""Recalculate the scheduler and time-accounting tables without starting tracing."""

import argparse
from pathlib import Path
from statistics import median

from bench_v11_slices import summary
from v11_series import enforce, read

SOURCE = Path(__file__).parent / "evidence-v11"
SUITES = (
    ("slices-5000", 0, "Скрытый родитель"),
    ("slices-hold-5000", 16, "Скрытый родитель и отложенная перерисовка дерева"),
    ("slices-visible-full", 2, "Видимый родитель"),
)
TITLES = {
    "standard": "Без расширения",
    "empty": "Пустой обработчик",
    "v10": "V10",
    "local": "Выборочная V11",
}


def decimal(x, digits=2):
    return f"{x:.{digits}f}".replace(".", ",")


def table(name, flag, title):
    p = SOURCE / name
    data = summary(p)
    meta = read(p / "meta.json")
    enforce(
        meta["flags"] == flag
        and meta["n"] == 5000
        and meta["rounds"] == 3
        and meta["groups"] == 8
        and data == read(p / "summary.json"),
        "Invalid proof",
    )
    lines = [
        f"### {title}",
        "",
        f"[Результаты]({name}/summary.json) · [Интервалы и исходные времена]({name}/raw.jsonl.gz)",
        "",
        "| Вариант | До выбора без ETW | С ETW | Разница в парах | На ЦП | Вне ЦП | Худший до выбора | Вне ЦП в худшем | Самая длинная пауза в худшем | Ноль по GetThreadTimes |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for k, title in TITLES.items():
        first = data["stats"][k]["first"]
        open_time = first["phases"]["open"]
        worst = max(
            [r["cycles"][0]["open"] for r in data["raw"] if r["label"] == k and r["traced"]],
            key=lambda s: s["duration"],
        )
        cols = [
            first["plain"]["median"],
            open_time["duration"]["median"],
            first["observerDifference"]["median"],
            open_time["running"]["median"],
            open_time["off"]["median"],
            worst["duration"],
            worst["off"],
            worst["maxGap"],
        ]
        lines.append(
            "| "
            + title
            + " | "
            + " | ".join(decimal(v) for v in cols)
            + f" | {first['clockZero']} из 8 |"
        )
    obs = [r for r in data["raw"] if r["traced"]]
    ratios = [v["cycles"] / v["total"]["running"] / 1e6 for r in obs for v in r["cycles"]]
    c = data["calibration"]
    zeros = sum(r["cycles"][0]["cpu"] == 0 for r in obs)
    lines += [
        "",
        f"Контроль паузы дал {decimal(c['pause']['duration']['median'])} мс, из них вне ЦП {decimal(c['pause']['off']['median'])} мс. В отрезке активных вычислений медиана времени на ЦП {decimal(c['busy']['running']['median'])} мс. Нулевое изменение GetThreadTimes отмечено {zeros} раз из 32. Отношение прироста числа циклов к времени, когда поток назначен процессору, в медиане составило {decimal(median(ratios))} млн циклов на мс за 96 полных циклов с трассировкой. Отмеченных пересечений с игрой или редактором на границах испытаний — {data['busy']}.",
        "",
    ]
    return lines


def generate():
    lines = [
        "# Распределение времени на собственном потоке оконной процедуры",
        "",
        "Восемь групп на каждый сценарий, внутри каждой по два процесса на вариант с чередованием включения трассировки. В процессе три создания дерева по 5 000 узлов. В таблицах показан первый вход до подтверждения выбора, время в мс. Приведены медианы, для разницы взята медиана разностей внутри групп. Медианы отдельных показателей вычислены независимо. Худший процесс определён по времени до выбора среди восьми с трассировкой. При таком объёме P95 совпадает с максимумом. GetThreadTimes и число циклов измерялись для полного цикла с уничтожением окна.",
        "",
        "Используется [отдельный сеанс ETW](https://learn.microsoft.com/en-us/windows/win32/etw/configuring-and-starting-a-systemtraceprovider-session) с единственным флагом CSWITCH и часами QPC. События [переключения потока](https://learn.microsoft.com/en-us/windows/win32/etw/cswitch) поступают в память. Сохраняются только входы и выходы главного потока собственного тестового окна без номеров процессов или потоков, имён, текста, стека или содержимого окон. Трасса ETL не создаётся. Обычная сборка и реальные сравнения это средство не загружают.",
        "",
        "Перед серией внутри каждого процесса выполняются Sleep(30) и активный цикл до 10 мс по QPC. Для времени вне ЦП суммируются пересечения пар переключений с интервалами действий. Время на ЦП означает, что поток был назначен процессору. Это верхняя оценка времени исполнения собственных инструкций. Отдельно неизвестны вклад прерываний и причины ожидания ресурсов. Внешняя запись теряется при переполнении, потерях событий или неполной паре, тогда серия отклоняется. Первую серию видимого дерева отклонили из-за 1 334 записей сверх лимита 32 768. В повторной серии увеличили ёмкость до 262 144.",
        "",
    ]
    for suite in SUITES:
        lines.extend(table(*suite))
    lines += [
        "## Пересчёт и воспроизведение",
        "",
        "Проверка сохранённых данных не требует запуска системной трассировки.",
        "",
        "~~~powershell",
        r".\.venv\Scripts\python.exe -B -X utf8 v11_slices_report.py --check",
        r".\.venv\Scripts\python.exe -B -X utf8 -m unittest test_v11_slices",
        "~~~",
        "",
        "Для новой серии нужны права на создание сеанса ETW. Эти команды относятся только к отдельному стенду. Разные значения --flags равны 0, 16 и 2. Для каждой серии нужно свободное имя каталога.",
        "",
        "~~~powershell",
        r".\compile-v11-slices.cmd",
        r'.\compile-v10.cmd "<исходники V10>" "bench_v11_slices10.cpp" slices10',
        r'.\compile-v10.cmd "." "bench_v11_slices11.cpp" slices11',
        r".\.venv\Scripts\python.exe -B -X utf8 bench_v11_slices.py .work\repeat-slices --flags 0",
        "~~~",
        "",
    ]
    return "\n".join(lines)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    text = generate()
    p = SOURCE / "slices-ru.md"
    if args.check:
        enforce(p.read_text("utf8") == text, "Report mismatch")
        print("Verified", p.name)
    else:
        with p.open("x", encoding="utf8", newline="\n") as writer:
            writer.write(text)
