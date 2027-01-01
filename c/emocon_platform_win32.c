/* Windows (Win32) platform backend for Emocon:
 * - Zero-clipboard Unicode insertion via SendInput(KEYEVENTF_UNICODE)
 * - Always-on-top, non-activating clicks, multi-monitor pointer lookup, and last-window focus handoff. */
#include "emocon_ibus.h"
#include "emocon_x11.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>

static HWND volatile g_emocon_hwnd = NULL;
static HWND volatile g_last_target_hwnd = NULL;
static LONG volatile g_hotkey_started = 0;
/* 0 = pending/unknown, 1 = registered (Win+Shift+.), 2 = registration failed (conflict/unavailable) */
static LONG volatile g_hotkey_status = 0;

static HWND load_emocon_hwnd(void) {
    return (HWND)InterlockedCompareExchangePointer((PVOID volatile *)&g_emocon_hwnd, NULL, NULL);
}

static void store_emocon_hwnd(HWND h) {
    InterlockedExchangePointer((PVOID volatile *)&g_emocon_hwnd, (PVOID)h);
}

static HWND load_target_hwnd(void) {
    return (HWND)InterlockedCompareExchangePointer((PVOID volatile *)&g_last_target_hwnd, NULL, NULL);
}

static void store_target_hwnd(HWND h) {
    InterlockedExchangePointer((PVOID volatile *)&g_last_target_hwnd, (PVOID)h);
}

static void write_win32_wake_payload_str(const char *msg) {
    HANDLE fm = OpenFileMappingW(FILE_MAP_WRITE, FALSE, L"Local\\EmoconWakePayload");
    if (!fm) return;
    char *view = (char *)MapViewOfFile(fm, FILE_MAP_WRITE, 0, 0, 1024);
    if (view) {
        size_t n = msg ? strlen(msg) : 0;
        if (n >= 512) n = 511;
        if (n > 0) memcpy(view, msg, n);
        view[n] = '\0';
        UnmapViewOfFile(view);
    }
    CloseHandle(fm);
}

static DWORD WINAPI emocon_win32_hotkey_thread(LPVOID param) {
    (void)param;
    /* Register Win+Shift+. (0xBE = VK_OEM_PERIOD) as global toggle hotkey */
    if (!RegisterHotKey(NULL, 1, MOD_WIN | MOD_SHIFT | MOD_NOREPEAT, 0xBE)) {
        InterlockedExchange(&g_hotkey_status, 2);
        InterlockedExchange(&g_hotkey_started, 0);
        return 0;
    }
    InterlockedExchange(&g_hotkey_status, 1);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        HWND self_hwnd = load_emocon_hwnd();
        if (msg.message == WM_HOTKEY && msg.wParam == 1) {
            /* NEVER hide or foreground windows off-thread! Capture foreground target if currently
             * hidden (or not yet realized after --background launch), then route the toggle cleanly
             * through GTK's main loop via EmoconWakeEvent so hide_window_to_bg() invalidates
             * show_generation and pending operations properly. */
            if (!self_hwnd || !IsWindow(self_hwnd) || !IsWindowVisible(self_hwnd)) {
                HWND fg = GetForegroundWindow();
                if (fg && fg != self_hwnd) store_target_hwnd(fg);
            }
            write_win32_wake_payload_str("__toggle__");
            HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\EmoconWakeEvent");
            if (ev) {
                SetEvent(ev);
                CloseHandle(ev);
            }
        }
    }
    UnregisterHotKey(NULL, 1);
    InterlockedExchange(&g_hotkey_started, 0);
    return 0;
}

static void ensure_win32_hotkey(void) {
    if (InterlockedCompareExchange(&g_hotkey_started, 1, 0) == 0) {
        HANDLE th = CreateThread(NULL, 0, emocon_win32_hotkey_thread, NULL, 0, NULL);
        if (th) {
            CloseHandle(th);
        } else {
            InterlockedExchange(&g_hotkey_started, 0);
        }
    }
}

static void capture_last_target(void) {
    HWND fg = GetForegroundWindow();
    HWND self_hwnd = load_emocon_hwnd();
    if (fg && fg != self_hwnd) {
        store_target_hwnd(fg);
    }
}

void emocon_x11_set_window_states(unsigned long xid, bool above, bool sticky) {
    (void)sticky;
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    store_emocon_hwnd(hwnd);
    capture_last_target();
    SetWindowPos(
        hwnd,
        above ? HWND_TOPMOST : HWND_NOTOPMOST,
        0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void emocon_x11_set_accept_input(unsigned long xid, bool accept) {
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    store_emocon_hwnd(hwnd);
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (accept) {
        ex &= ~WS_EX_NOACTIVATE;
    } else {
        ex |= WS_EX_NOACTIVATE;
    }
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);
}

void emocon_x11_activate_window(unsigned long xid, unsigned long timestamp) {
    (void)timestamp;
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    store_emocon_hwnd(hwnd);
    capture_last_target();
    SetForegroundWindow(hwnd);
}

void emocon_x11_set_position_hint(unsigned long xid, int x, int y, int w, int h, int min_w, int min_h) {
    (void)min_w; (void)min_h;
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    store_emocon_hwnd(hwnd);
    SetWindowPos(hwnd, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

void emocon_x11_move_window(unsigned long xid, int x, int y) {
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    store_emocon_hwnd(hwnd);
    SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void emocon_x11_resize_window(unsigned long xid, int w, int h) {
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    store_emocon_hwnd(hwnd);
    SetWindowPos(hwnd, NULL, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

bool emocon_x11_get_window_pos(unsigned long xid, int *out_x, int *out_y) {
    if (!xid) return false;
    RECT r;
    if (!GetWindowRect((HWND)(uintptr_t)xid, &r)) return false;
    if (out_x) *out_x = (int)r.left;
    if (out_y) *out_y = (int)r.top;
    return true;
}

bool emocon_x11_get_pointer_pos(int *out_x, int *out_y) {
    POINT pt;
    if (!GetCursorPos(&pt)) return false;
    if (out_x) *out_x = (int)pt.x;
    if (out_y) *out_y = (int)pt.y;
    return true;
}

bool emocon_x11_withdraw_window(unsigned long xid) {
    if (!xid) return false;
    ShowWindow((HWND)(uintptr_t)xid, SW_HIDE);
    return true;
}

void emocon_x11_map_no_focus(unsigned long xid, bool above, bool sticky, bool has_pos, int x, int y, int w, int h) {
    (void)sticky;
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    if (has_pos) {
        SetWindowPos(hwnd, above ? HWND_TOPMOST : HWND_NOTOPMOST, x, y, w, h, SWP_NOACTIVATE);
    }
}

bool emocon_ibus_init(void) {
    capture_last_target();
    ensure_win32_hotkey();
    return true;
}

bool emocon_ibus_probe_readonly(void) {
    return true;
}

void emocon_ibus_set_fail_cb(EmoconIbusFailFn cb, void *user_data) {
    (void)cb; (void)user_data;
}

static bool win32_hwnd_is_verified_foreground(HWND expected) {
    HWND self_hwnd = load_emocon_hwnd();
    if (!expected || !IsWindow(expected) || expected == self_hwnd) {
        return false;
    }
    return GetForegroundWindow() == expected && load_target_hwnd() == expected;
}

int emocon_ibus_commit_for_target(const char *utf8_text, uint64_t target_token) {
    if (!utf8_text || !*utf8_text) return 0;
    if (target_token == EMOCON_TARGET_INVALID) return -1;
    if (emocon_delivery_disabled_for_test()) return 1;
    /* Use the immutable HWND captured before the host delivery delay when provided;
     * abort immediately with -1 if foreground or remembered target changed. */
    HWND target = (target_token != 0) ? (HWND)(uintptr_t)target_token : load_target_hwnd();
    if (!win32_hwnd_is_verified_foreground(target)) {
        return -1;
    }
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8_text, -1, NULL, 0);
    if (wlen <= 1) return 0;
    wchar_t *wbuf = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wbuf) return 0;
    MultiByteToWideChar(CP_UTF8, 0, utf8_text, -1, wbuf, wlen);

    int n_units = wlen - 1;
    INPUT *inputs = (INPUT *)calloc((size_t)(n_units * 2), sizeof(INPUT));
    if (!inputs) {
        free(wbuf);
        return 0;
    }
    for (int i = 0; i < n_units; i++) {
        inputs[i * 2].type = INPUT_KEYBOARD;
        inputs[i * 2].ki.wVk = 0;
        inputs[i * 2].ki.wScan = (WORD)wbuf[i];
        inputs[i * 2].ki.dwFlags = KEYEVENTF_UNICODE;

        inputs[i * 2 + 1].type = INPUT_KEYBOARD;
        inputs[i * 2 + 1].ki.wVk = 0;
        inputs[i * 2 + 1].ki.wScan = (WORD)wbuf[i];
        inputs[i * 2 + 1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
    }
    /* Revalidate the SAME immutable target immediately before SendInput so a foreground switch
     * during UTF-16 conversion or hotkey thread update can never inject private text into another app. */
    if (!win32_hwnd_is_verified_foreground(target)) {
        free(inputs);
        free(wbuf);
        return -1;
    }
    UINT sent = SendInput((UINT)(n_units * 2), inputs, (int)sizeof(INPUT));
    free(inputs);
    free(wbuf);
    return (sent == (UINT)(n_units * 2)) ? 1 : 0;
}

bool emocon_ibus_commit(const char *utf8_text) {
    return emocon_ibus_commit_for_target(utf8_text, 0) == 1;
}

bool emocon_ibus_has_pending(void) { return false; }

void emocon_ibus_restore_sync(void) {}

static bool win32_focus_target(HWND target) {
    HWND self_hwnd = load_emocon_hwnd();
    if (target && IsWindow(target) && target != self_hwnd) {
        HWND cur = GetForegroundWindow();
        if (cur && cur != self_hwnd && cur != target) {
            return false;
        }
        if (!SetForegroundWindow(target)) {
            return false;
        }
        return GetForegroundWindow() == target && load_target_hwnd() == target;
    }
    return false;
}

uint64_t emocon_bridge_capture_target(void) {
    if (emocon_delivery_disabled_for_test()) return 0;
    HWND target = load_target_hwnd();
    if (!win32_focus_target(target)) {
        return EMOCON_TARGET_INVALID;
    }
    return (uint64_t)(uintptr_t)target;
}

uint64_t emocon_bridge_peek_target(void) {
    if (emocon_delivery_disabled_for_test()) return 0;
    HWND target = load_target_hwnd();
    HWND self_hwnd = load_emocon_hwnd();
    if (!target || !IsWindow(target) || target == self_hwnd) {
        return EMOCON_TARGET_INVALID;
    }
    return (uint64_t)(uintptr_t)target;
}

uint64_t emocon_bridge_capture_online_target(void) {
    uint64_t tok = emocon_bridge_peek_target();
    return (tok == 0) ? EMOCON_TARGET_INVALID : tok;
}

bool emocon_bridge_focus_last(void) {
    return !emocon_delivery_disabled_for_test() && win32_focus_target(load_target_hwnd());
}

bool emocon_bridge_paste_clipboard_for_target(uint64_t target_token) {
    if (emocon_delivery_disabled_for_test() || target_token == EMOCON_TARGET_INVALID) return false;
    HWND target = (target_token != 0) ? (HWND)(uintptr_t)target_token : load_target_hwnd();
    if (!win32_focus_target(target)) return false;
    Sleep(35);
    /* Revalidate the SAME immutable target after Sleep(35); abort if foreground OR target changed. */
    if (!win32_hwnd_is_verified_foreground(target)) {
        return false;
    }
    INPUT in[4];
    memset(in, 0, sizeof(in));
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_CONTROL;
    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = 'V';
    in[2].type = INPUT_KEYBOARD; in[2].ki.wVk = 'V'; in[2].ki.dwFlags = KEYEVENTF_KEYUP;
    in[3].type = INPUT_KEYBOARD; in[3].ki.wVk = VK_CONTROL; in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    UINT sent = SendInput(4, in, sizeof(INPUT));
    return sent == 4;
}

bool emocon_bridge_copy_selection(void) { return false; }

bool emocon_bridge_paste_clipboard(void) {
    return emocon_bridge_paste_clipboard_for_target(0);
}

bool emocon_bridge_is_legacy(void) {
    return false;
}

bool emocon_bridge_wayland_vk_ready(void) {
    return false;
}

bool emocon_bridge_wayland_vk_direct_active(void) {
    return false;
}

int emocon_bridge_hotkey_status(void) {
    return (int)InterlockedCompareExchange(&g_hotkey_status, 0, 0);
}

bool emocon_bridge_get_pointer_monitor(int *px, int *py, int *mx, int *my, int *mw, int *mh) {
    POINT pt;
    if (!GetCursorPos(&pt)) return false;
    HMONITOR hmon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hmon, &mi)) return false;
    if (px) *px = (int)pt.x;
    if (py) *py = (int)pt.y;
    if (mx) *mx = (int)mi.rcWork.left;
    if (my) *my = (int)mi.rcWork.top;
    if (mw) *mw = (int)(mi.rcWork.right - mi.rcWork.left);
    if (mh) *mh = (int)(mi.rcWork.bottom - mi.rcWork.top);
    return true;
}
