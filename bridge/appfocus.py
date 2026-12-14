"""Bring a launched app's window to the front.

Starting an app that is already running does not open anything: the launcher
just signals the running copy. And the bridge is a background process, so
Windows' foreground lock refuses to let it - or the app it signalled - raise a
window. The result on screen is nothing at all, which reads as "the button is
broken".

So after launching we find the app's own top-level window and raise it here.
The AttachThreadInput dance is what makes SetForegroundWindow work from a
process that does not currently own the foreground.

Every ctypes call declares argtypes and restype: on 64-bit Windows the handles
are 64-bit while ctypes defaults to C int, and an undeclared call silently
truncates them.
"""
import ctypes
import os
from ctypes import wintypes

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

WNDENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

user32.EnumWindows.argtypes = [WNDENUMPROC, wintypes.LPARAM]
user32.EnumWindows.restype = wintypes.BOOL
user32.GetWindowTextLengthW.argtypes = [wintypes.HWND]
user32.GetWindowTextLengthW.restype = ctypes.c_int
user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.GetWindowTextW.restype = ctypes.c_int
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.IsWindowVisible.restype = wintypes.BOOL
user32.IsIconic.argtypes = [wintypes.HWND]
user32.IsIconic.restype = wintypes.BOOL
user32.GetWindow.argtypes = [wintypes.HWND, wintypes.UINT]
user32.GetWindow.restype = wintypes.HWND
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND,
                                            ctypes.POINTER(wintypes.DWORD)]
user32.GetWindowThreadProcessId.restype = wintypes.DWORD
user32.GetForegroundWindow.argtypes = []
user32.GetForegroundWindow.restype = wintypes.HWND
user32.SetForegroundWindow.argtypes = [wintypes.HWND]
user32.SetForegroundWindow.restype = wintypes.BOOL
user32.BringWindowToTop.argtypes = [wintypes.HWND]
user32.BringWindowToTop.restype = wintypes.BOOL
user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
user32.ShowWindow.restype = wintypes.BOOL
user32.AttachThreadInput.argtypes = [wintypes.DWORD, wintypes.DWORD, wintypes.BOOL]
user32.AttachThreadInput.restype = wintypes.BOOL
user32.AllowSetForegroundWindow.argtypes = [wintypes.DWORD]
user32.AllowSetForegroundWindow.restype = wintypes.BOOL

kernel32.GetCurrentThreadId.argtypes = []
kernel32.GetCurrentThreadId.restype = wintypes.DWORD
kernel32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
kernel32.OpenProcess.restype = wintypes.HANDLE
kernel32.QueryFullProcessImageNameW.argtypes = [
    wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR,
    ctypes.POINTER(wintypes.DWORD)]
kernel32.QueryFullProcessImageNameW.restype = wintypes.BOOL
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
kernel32.CloseHandle.restype = wintypes.BOOL

ASFW_ANY = 0xFFFFFFFF
GW_OWNER = 4
SW_SHOW = 5
SW_RESTORE = 9
PROCESS_QUERY_LIMITED_INFORMATION = 0x1000


def allow_foreground():
    """Let the process we are about to start take the foreground itself."""
    user32.AllowSetForegroundWindow(ASFW_ANY)


def _window_text(hwnd):
    length = user32.GetWindowTextLengthW(hwnd)
    if length <= 0:
        return ""
    buf = ctypes.create_unicode_buffer(length + 1)
    user32.GetWindowTextW(hwnd, buf, length + 1)
    return buf.value


def _exe_name(hwnd):
    pid = wintypes.DWORD()
    user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
    handle = kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid.value)
    if not handle:
        return ""
    try:
        buf = ctypes.create_unicode_buffer(1024)
        size = wintypes.DWORD(1024)
        if kernel32.QueryFullProcessImageNameW(handle, 0, buf, ctypes.byref(size)):
            return os.path.basename(buf.value).lower()
        return ""
    finally:
        kernel32.CloseHandle(handle)


def find_window(label, target=None):
    """The app's main window, or None.

    Matched on the window title against the menu label, and on the owning
    executable when the app was launched from one - a Store app or a web app
    runs inside a host process, so the title is all there is to go on there.

    Ranked rather than first-match: an app can own several top-level windows
    (hidden IME and notification helpers, a webview host beside the shell), and
    the one worth raising is the visible, unowned one whose title is the app.
    """
    want_title = label.strip().lower()
    want_exe = None
    if target and target.lower().endswith(".exe"):
        want_exe = os.path.basename(target).lower()

    best = [None, -1]  # hwnd, score

    def visit(hwnd, _):
        title = _window_text(hwnd).strip().lower()
        if not title:
            return True

        score = 0
        if title == want_title:
            score += 100
        elif want_title and title.startswith(want_title):
            score += 60
        elif want_title and want_title in title:
            score += 30

        exe = _exe_name(hwnd)
        if want_exe and exe == want_exe:
            score += 80

        if score == 0:
            return True

        # A window nobody owns is the app's own; the rest are dialogs and
        # helpers that happen to carry the same name.
        if not user32.GetWindow(hwnd, GW_OWNER):
            score += 20
        if user32.IsWindowVisible(hwnd):
            score += 10

        if score > best[1]:
            best[0], best[1] = hwnd, score
        return True

    user32.EnumWindows(WNDENUMPROC(visit), 0)
    return best[0]


def raise_window(label, target=None):
    """Show and focus the app's window. False if it has none (yet)."""
    hwnd = find_window(label, target)
    if not hwnd:
        return False

    if user32.IsIconic(hwnd):
        user32.ShowWindow(hwnd, SW_RESTORE)
    elif not user32.IsWindowVisible(hwnd):
        # An app sitting in the tray keeps its window alive but hidden.
        user32.ShowWindow(hwnd, SW_SHOW)

    # Windows only grants the foreground to the thread that already owns it,
    # so borrow its input queue for the length of the call.
    foreground = user32.GetForegroundWindow()
    fg_thread = user32.GetWindowThreadProcessId(foreground, None) if foreground else 0
    my_thread = kernel32.GetCurrentThreadId()

    attached = False
    if fg_thread and fg_thread != my_thread:
        attached = bool(user32.AttachThreadInput(my_thread, fg_thread, True))
    try:
        user32.BringWindowToTop(hwnd)
        ok = bool(user32.SetForegroundWindow(hwnd))
    finally:
        if attached:
            user32.AttachThreadInput(my_thread, fg_thread, False)

    return ok or user32.GetForegroundWindow() == hwnd
