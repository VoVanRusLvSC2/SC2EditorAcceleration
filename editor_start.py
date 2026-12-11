"""Start Galaxy Editor and run its document search in the launcher process."""

import argparse
from pathlib import Path
from catalog_launch import start_editor
import tkinter as tk
from tkinter import filedialog, messagebox

from direct_open import FLAGS, command


def main():
    parser = argparse.ArgumentParser(exit_on_error=False)
    parser.add_argument("--module", choices=FLAGS, default="Terrain")
    parser.add_argument("map", type=Path, nargs="?")
    args = parser.parse_args()
    document = args.map
    if document is None:
        root = tk.Tk()
        root.withdraw()
        try:
            choice = filedialog.askopenfilename(
                parent=root,
                title="Открыть в SC2 Editor Acceleration",
                filetypes=[("Карты и моды StarCraft II", "*.SC2Map *.SC2Mod")],
            )
        finally:
            root.destroy()
        if not choice:
            return
        document = Path(choice)

    document = document.resolve(strict=True)
    editor = command(document, args.module)
    import win32api
    import win32process
    from model_picker import run_picker

    with start_editor(editor) as pid:
        win32process.SetPriorityClass(
            win32api.GetCurrentProcess(), win32process.BELOW_NORMAL_PRIORITY_CLASS
        )
        run_picker(pid, document, early_index=True)


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        root = tk.Tk()
        root.withdraw()
        messagebox.showerror("SC2 Editor Acceleration", str(exc), parent=root)
        root.destroy()
        raise SystemExit(1)
