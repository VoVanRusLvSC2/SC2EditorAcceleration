"""Bound the first cross-thread owner check before showing the search tool."""

import ctypes as c

import modules as win
import picker_windows as ui


def responsive(hwnd, timeout=2):
    reply = c.c_size_t()
    return bool(win.send_timeout(hwnd, 0, 0, 0, 2, timeout, c.byref(reply)))


class FirstAnchor:
    """Only for the first display of a document button. Never cache readiness."""

    def __init__(self):
        self.misses = 0

    def reset(self):
        self.misses = 0

    def retry_ms(self):
        # Bound additional traffic during a long UI build.
        if self.misses == 0 or self.misses > 8:
            return 150
        return 40 if self.misses <= 4 else 80

    def ready(self, picker, hwnd, title):
        def same_document():
            return (
                ui.pid_of(hwnd) == picker.pid
                and ui.visible(hwnd)
                and ui.enabled(hwnd)
                and ui.caption(hwnd) == title
                and picker.valid_doc(hwnd)
                and (picker.private or (ui.foreground() == hwnd and win.active_frame(hwnd)))
            )

        if not same_document():
            self.reset()
            return False
        if not responsive(hwnd):
            self.misses = min(9, self.misses + 1)
            return False
        self.reset()
        return same_document()
