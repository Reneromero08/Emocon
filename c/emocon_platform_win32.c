/* Windows (Win32) platform backend for Emocon:
 * - Zero-clipboard Unicode insertion via SendInput(KEYEVENTF_UNICODE)
 * - Always-on-top, non-activating clicks, multi-monitor pointer lookup, and last-window focus handoff. */
#include "emocon_ibus.h"
#include "emocon_x11.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>

static HWND g_emocon_hwnd = NULL;
static HWND g_last_target_hwnd = NULL;
static bool g_hotkey_started = false;

static DWORD WINAPI emocon_win32_hotkey_thread(LPVOID param) {
    (void)param;
    /* Register Win+Shift+. (0xBE = VK_OEM_PERIOD) as global toggle hotkey */
    if (!RegisterHotKey(NULL, 1, MOD_WIN | MOD_SHIFT | MOD_NOREPEAT, 0xBE)) {
        g_hotkey_started = false;
        return 0;
    }
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_HOTKEY && msg.wParam == 1 && g_emocon_hwnd && IsWindow(g_emocon_hwnd)) {
            if (IsWindowVisible(g_emocon_hwnd)) {
                ShowWindow(g_emocon_hwnd, SW_HIDE);
                if (g_last_target_hwnd && IsWindow(g_last_target_hwnd)) {
                    SetForegroundWindow(g_last_target_hwnd);
                }
            } else {
                HWND fg = GetForegroundWindow();
                if (fg && fg != g_emocon_hwnd) g_last_target_hwnd = fg;
                HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\EmoconWakeEvent");
                if (ev) {
                    SetEvent(ev);
                    CloseHandle(ev);
                } else {
                    ShowWindow(g_emocon_hwnd, SW_SHOW);
                    SetForegroundWindow(g_emocon_hwnd);
                }
            }
        }
    }
    UnregisterHotKey(NULL, 1);
    g_hotkey_started = false;
    return 0;
}

static void ensure_win32_hotkey(void) {
    if (!g_hotkey_started) {
        g_hotkey_started = true;
        HANDLE th = CreateThread(NULL, 0, emocon_win32_hotkey_thread, NULL, 0, NULL);
        if (th) CloseHandle(th);
    }
}

static void capture_last_target(void) {
    HWND fg = GetForegroundWindow();
    if (fg && fg != g_emocon_hwnd) {
        g_last_target_hwnd = fg;
    }
}

void emocon_x11_set_window_states(unsigned long xid, bool above, bool sticky) {
    (void)sticky;
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    g_emocon_hwnd = hwnd;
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
    g_emocon_hwnd = hwnd;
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
    g_emocon_hwnd = hwnd;
    capture_last_target();
    SetForegroundWindow(hwnd);
}

void emocon_x11_set_position_hint(unsigned long xid, int x, int y, int w, int h, int min_w, int min_h) {
    (void)min_w; (void)min_h;
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    g_emocon_hwnd = hwnd;
    SetWindowPos(hwnd, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

void emocon_x11_move_window(unsigned long xid, int x, int y) {
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    g_emocon_hwnd = hwnd;
    SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void emocon_x11_resize_window(unsigned long xid, int w, int h) {
    if (!xid) return;
    HWND hwnd = (HWND)(uintptr_t)xid;
    g_emocon_hwnd = hwnd;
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

static bool win32_target_is_verified_foreground(void) {
    if (!g_last_target_hwnd || !IsWindow(g_last_target_hwnd) || g_last_target_hwnd == g_emocon_hwnd) {
        return false;
    }
    return GetForegroundWindow() == g_last_target_hwnd;
}

bool emocon_ibus_commit(const char *utf8_text) {
    if (!utf8_text || !*utf8_text) return false;
    /* Always require a live, verified, intended foreground target before injecting any keystrokes. */
    if (!win32_target_is_verified_foreground()) {
        return false;
    }
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8_text, -1, NULL, 0);
    if (wlen <= 1) return false;
    wchar_t *wbuf = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wbuf) return false;
    MultiByteToWideChar(CP_UTF8, 0, utf8_text, -1, wbuf, wlen);

    int n_units = wlen - 1;
    INPUT *inputs = (INPUT *)calloc((size_t)(n_units * 2), sizeof(INPUT));
    if (!inputs) {
        free(wbuf);
        return false;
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
    UINT sent = SendInput((UINT)(n_units * 2), inputs, (int)sizeof(INPUT));
    free(inputs);
    free(wbuf);
    return sent == (UINT)(n_units * 2);
}

bool emocon_ibus_has_pending(void) { return false; }

void emocon_ibus_restore_sync(void) {}

bool emocon_bridge_focus_last(void) {
    if (g_last_target_hwnd && IsWindow(g_last_target_hwnd) && g_last_target_hwnd != g_emocon_hwnd) {
        if (!SetForegroundWindow(g_last_target_hwnd)) {
            return false;
        }
        return GetForegroundWindow() == g_last_target_hwnd;
    }
    return false;
}

bool emocon_bridge_paste_clipboard(void) {
    if (!emocon_bridge_focus_last()) return false;
    Sleep(35);
    if (!win32_target_is_verified_foreground()) {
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
