"""Read the original Module menu on the Toolkit worker's private Windows desktop."""
from contextlib import contextmanager
import ctypes as c
from ctypes import wintypes as w
from pathlib import PureWindowsPath
import re
import time

user = c.WinDLL("user32", use_last_error=True)
Callback = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
def api(name, result, *args):
    fn = getattr(user, name)
    fn.restype, fn.argtypes = result, args
    return fn

open_desk = api("OpenDesktopW", w.HANDLE, w.LPCWSTR,w.DWORD,w.BOOL,w.DWORD)
set_desk = api("SetThreadDesktop",w.BOOL,w.HANDLE)
thread_desk = api("GetThreadDesktop",w.HANDLE,w.DWORD)
kernel = c.WinDLL("kernel32")
close_desk = api("CloseDesktop", w.BOOL,w.HANDLE)
enum_windows = api("EnumDesktopWindows", w.BOOL,w.HANDLE,Callback,w.LPARAM)
get_pid = api("GetWindowThreadProcessId",w.DWORD,w.HWND,c.POINTER(w.DWORD))
get_text = api("GetWindowTextW",c.c_int,w.HWND,w.LPWSTR,c.c_int)
visible = api("IsWindowVisible",w.BOOL,w.HWND)
enabled = api("IsWindowEnabled",w.BOOL,w.HWND)
get_menu = api("GetMenu",w.HMENU,w.HWND)
count = api("GetMenuItemCount",c.c_int,w.HMENU)
label = api("GetMenuStringW",c.c_int,w.HMENU,w.UINT,w.LPWSTR,c.c_int,w.UINT)
submenu = api("GetSubMenu",w.HMENU,w.HMENU,c.c_int)
command = api("GetMenuItemID",w.UINT,w.HMENU,c.c_int)
flags = api("GetMenuState",w.UINT,w.HMENU,w.UINT,w.UINT)
post = api("PostMessageW",w.BOOL,w.HWND,w.UINT,w.WPARAM,w.LPARAM)


def caption(menu, index):
    buf = c.create_unicode_buffer(256)
    label(menu,index,buf,len(buf),0x400)
    return buf.value.split("\t")[0].replace("&","").strip()


def frames(desk,pid,menu_only=True):
    result = []
    @Callback
    def visit(hwnd,_):
        owner = w.DWORD()
        get_pid(hwnd,c.byref(owner))
        if owner.value == pid and visible(hwnd) and enabled(hwnd) and (not menu_only or get_menu(hwnd)):
            title = c.create_unicode_buffer(1024)
            get_text(hwnd,title,len(title))
            result.append((hwnd,title.value))
        return True
    c.set_last_error(0)
    if not enum_windows(desk,visit,0) and c.get_last_error():
        raise c.WinError(c.get_last_error())
    return result


class ThreadInfo(c.Structure):
    _fields_ = [("cbSize",w.DWORD),("flags",w.DWORD)] + [
        (field,w.HWND) for field in ("active","focus","capture","menuOwner","moveSize","caret")
    ] + [("caretRect",w.RECT)]

gui_thread = api("GetGUIThreadInfo",w.BOOL,w.DWORD,c.POINTER(ThreadInfo))


send_timeout = api("SendMessageTimeoutW",w.LPARAM,w.HWND,w.UINT,w.WPARAM,w.LPARAM,
                   w.UINT,w.UINT,c.POINTER(c.c_size_t))

def responsive_document(hwnd, expected):
    reply=c.c_size_t()
    if not send_timeout(hwnd,0,0,0,2,50,c.byref(reply)):
        return False
    title=c.create_unicode_buffer(1024)
    get_text(hwnd,title,len(title))
    return title.value==expected and active_frame(hwnd)


def active_frame(hwnd):
    info = ThreadInfo()
    info.cbSize = c.sizeof(info)
    thread = get_pid(hwnd,None)
    return thread and gui_thread(thread,c.byref(info)) and info.active == hwnd


def modules(session, receipt, requested=None, *, timeout=90):
    with private_desktop(receipt) as desk:
        return window_module(desk,receipt["pid"],requested,timeout=timeout)


@contextmanager
def private_desktop(receipt):
    name = "SC2Native-" + receipt["instanceId"]
    if not re.fullmatch(r"SC2Native-\{[0-9a-fA-F-]{36}\}", name):
        raise RuntimeError("Некорректный рабочий стол Toolkit")
    desk = open_desk(name,0,False,0xC1)
    if not desk:
        raise c.WinError(c.get_last_error())
    previous = thread_desk(kernel.GetCurrentThreadId())
    if not previous or not set_desk(desk):
        error = c.get_last_error()
        close_desk(desk)
        raise c.WinError(error)
    try:
        yield desk
    finally:
        if not set_desk(previous):
            raise c.WinError(c.get_last_error())
        close_desk(desk)



def map_caption(title):
    _, sep, body = title.partition(" - [")
    if sep and body.endswith("] - StarCraft II Editor"):
        document = PureWindowsPath(body.removesuffix("] - StarCraft II Editor").split(" > ",1)[0])
        if document.suffix.casefold() in (".sc2map",".sc2mod"):
            return document.name.casefold()
    return ""


def window_module(desk,pid,requested=None, *, timeout=90):
    windows = sorted(frames(desk,pid),key=lambda entry: not entry[1].startswith("Triggers - "))
    documents = {map_caption(title) for _,title in windows if map_caption(title)}
    if requested and any(active_frame(h) and title.split(" - ")[0] == requested and
                         map_caption(title) in documents for h,title in windows):
        return {"module":requested,"alreadyActive":True}
    for hwnd,title in windows:
        bar = get_menu(hwnd)
        for i in range(count(bar)):
            if caption(bar,i).casefold() not in ("module","modules","модуль","модули"):
                continue
            menu = submenu(bar,i)
            items = {caption(menu,j):command(menu,j) for j in range(count(menu))
                     if caption(menu,j) and not submenu(menu,j) and not flags(menu,j,0x400)&3}
            if requested is None:
                return list(items)
            if requested not in items:
                continue
            owner = w.DWORD()
            get_pid(hwnd,c.byref(owner))
            if owner.value!=pid or not post(hwnd,0x111,items[requested],0):
                raise RuntimeError("Команда модуля не доставлена")
            warm_windows = {h for h,t in windows if t.split(' - ')[0] == requested}
            from cutscene_layout import CutsceneLayout
            layout = CutsceneLayout(pid) if requested=="Cutscenes" and not warm_windows else None
            try:
                until = time.monotonic()+timeout
                retries = 0
                retry_after = time.monotonic()+1
                while time.monotonic()<until:
                    current_frames = frames(desk,pid,menu_only=False)
                    if layout:
                        layout.observe(current_frames)
                    for target,current in current_frames:
                        if current.split(" - ")[0].casefold()!=requested.casefold() or map_caption(current) not in documents:
                            continue
                        if active_frame(target):
                            if target in warm_windows:
                                return {'module':requested,'window':current}
                            if layout:
                                layout.restore()
                            if responsive_document(target,current):
                                return {"module":requested,"window":current}
                        elif retries < 2 and time.monotonic() >= retry_after and any(
                                t == "Messages - StarCraft II Editor" and active_frame(h) for h,t in current_frames):
                            get_pid(hwnd,c.byref(owner))
                            if owner.value == pid:
                                post(hwnd,0x111,items[requested],0)
                            retries += 1
                            retry_after = time.monotonic()+2
                    time.sleep(.04)
                raise RuntimeError("Редактор не подтвердил открытие выбранного модуля")
            finally:
                if layout:
                    layout.restore()
    raise RuntimeError("Меню Module недоступно в текущем окне редактора")
