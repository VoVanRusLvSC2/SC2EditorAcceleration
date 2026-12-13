"""Opt-in first-open profile. Runs inside the normal V13 launcher process."""
import os
from direct_open import FLAGS


def configure(args, initial, extra):
    from warm_windows import warm_order
    if initial not in FLAGS:
        raise ValueError(initial)
    names = ",".join(extra) or initial
    route = warm_order(initial, names)
    args.module = initial
    args.warm = bool(route)
    os.environ.update(SC2_ACCEL_INDEX="on-demand", SC2_V11_FAST_WARM="1",
                      SC2_ACCEL_WARM_MODULES=names)


def choose(args):
    import tkinter as tk
    from tkinter import ttk
    root = tk.Tk()
    root.title("SC2 Editor Acceleration   •   V14")
    root.resizable(False, False)
    body = ttk.Frame(root, padding=20)
    body.pack()
    choices = {}
    selected = []
    def select(name):
        selected.append((name, [k for k, v in choices.items() if v.get()]))
        root.destroy()
    def heading(text, row):
        ttk.Label(body, text=text, font=("Segoe UI", 11, "bold")).grid(
            row=row, columnspan=3, sticky="w", pady=(8, 6))
    heading("Подготовить дополнительно (по желанию)", 0)
    for i, name in enumerate(FLAGS):
        choices[name] = tk.BooleanVar(root)
        ttk.Checkbutton(body, text=name, variable=choices[name]).grid(
            row=1+i//3, column=i%3, sticky="w", pady=3)
    ttk.Label(body, text="Окна откроются по очереди с возвратом к первой вкладке.\n"
              "Ввод остановит подготовку. Индекс поиска строится по запросу.").grid(
              row=4, columnspan=3, sticky="w", pady=8)
    heading("Открыть файл сразу во вкладке" if args.map else "Выбрать вкладку и файл", 5)
    for i, name in enumerate(FLAGS):
        ttk.Button(body, text=name, width=19, command=lambda n=name: select(n)).grid(
            row=6+i//3, column=i%3, padx=2, pady=3, ipady=5)
    root.bind("<Escape>", lambda _: root.destroy())
    root.mainloop()
    if not selected:
        return False
    configure(args, *selected[0])
    return True
