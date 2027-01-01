/* macOS platform backend for Emocon (experimental, compiled in CI).
 * Zero-clipboard Unicode insertion via CoreGraphics CGEventKeyboardSetUnicodeString. */
#include "emocon_ibus.h"
#include "emocon_x11.h"

#include <ApplicationServices/ApplicationServices.h>
#include <glib.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void emocon_x11_set_window_states(unsigned long xid, bool above, bool sticky) {
    (void)xid; (void)above; (void)sticky;
}

void emocon_x11_set_accept_input(unsigned long xid, bool accept) {
    (void)xid; (void)accept;
}

void emocon_x11_activate_window(unsigned long xid, unsigned long timestamp) {
    (void)xid; (void)timestamp;
}

void emocon_x11_set_position_hint(unsigned long xid, int x, int y, int w, int h, int min_w, int min_h) {
    (void)xid; (void)x; (void)y; (void)w; (void)h; (void)min_w; (void)min_h;
}

void emocon_x11_move_window(unsigned long xid, int x, int y) {
    (void)xid; (void)x; (void)y;
}

void emocon_x11_resize_window(unsigned long xid, int w, int h) {
    (void)xid; (void)w; (void)h;
}

bool emocon_x11_get_window_pos(unsigned long xid, int *out_x, int *out_y) {
    (void)xid; (void)out_x; (void)out_y;
    return false;
}

bool emocon_x11_get_pointer_pos(int *out_x, int *out_y) {
    CGEventRef ev = CGEventCreate(NULL);
    if (!ev) return false;
    CGPoint pt = CGEventGetLocation(ev);
    CFRelease(ev);
    if (out_x) *out_x = (int)pt.x;
    if (out_y) *out_y = (int)pt.y;
    return true;
}

bool emocon_x11_withdraw_window(unsigned long xid) {
    (void)xid;
    return false;
}

void emocon_x11_map_no_focus(unsigned long xid, bool above, bool sticky, bool has_pos, int x, int y, int w, int h) {
    (void)xid; (void)above; (void)sticky; (void)has_pos; (void)x; (void)y; (void)w; (void)h;
}

bool emocon_ibus_init(void) {
    return true;
}

bool emocon_ibus_probe_readonly(void) {
    return AXIsProcessTrusted() ? true : false;
}

void emocon_ibus_set_fail_cb(EmoconIbusFailFn cb, void *user_data) {
    (void)cb; (void)user_data;
}

bool emocon_ibus_commit(const char *utf8_text) {
    if (!utf8_text || !*utf8_text) return false;
    if (emocon_delivery_disabled_for_test()) return true;
    if (!AXIsProcessTrusted()) return false;
    glong u16_len = 0;
    gunichar2 *u16 = g_utf8_to_utf16(utf8_text, -1, NULL, &u16_len, NULL);
    if (!u16 || u16_len <= 0) {
        g_free(u16);
        return false;
    }
    CGEventSourceRef src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
    bool posted_all = true;
    /* CoreGraphics caps CGEventKeyboardSetUnicodeString at 20 UTF-16 code units per event */
    for (glong off = 0; off < u16_len; ) {
        glong chunk = u16_len - off;
        if (chunk > 20) chunk = 20;
        /* Never split a UTF-16 surrogate pair across chunks */
        if (chunk == 20 && off + chunk < u16_len
            && u16[off + chunk - 1] >= 0xD800 && u16[off + chunk - 1] <= 0xDBFF) {
            chunk--;
        }
        CGEventRef down = CGEventCreateKeyboardEvent(src, 0, true);
        CGEventRef up = CGEventCreateKeyboardEvent(src, 0, false);
        if (down && up) {
            CGEventKeyboardSetUnicodeString(down, (UniCharCount)chunk, (const UniChar *)(u16 + off));
            CGEventKeyboardSetUnicodeString(up, (UniCharCount)chunk, (const UniChar *)(u16 + off));
            CGEventPost(kCGHIDEventTap, down);
            CGEventPost(kCGHIDEventTap, up);
        } else {
            posted_all = false;
        }
        if (down) CFRelease(down);
        if (up) CFRelease(up);
        off += chunk;
    }
    if (src) CFRelease(src);
    g_free(u16);
    return posted_all;
}

static bool macos_experimental_direct_enabled(void) {
    const char *v = getenv("EMOCON_MACOS_EXPERIMENTAL_DIRECT");
    if (!v) return false;
    return strcmp(v, "1") == 0 || strcmp(v, "true") == 0 || strcmp(v, "TRUE") == 0;
}

/* Return the immutable CoreGraphics CGWindowID of the frontmost normal-layer on-screen window
 * belonging to another process (0 if none found). Used to fail closed when target focus shifts. */
static uint64_t macos_frontmost_other_window_id(void) {
    CFArrayRef list = CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
        kCGNullWindowID);
    if (!list) return 0;
    pid_t self_pid = getpid();
    CFIndex n = CFArrayGetCount(list);
    uint64_t found = 0;
    for (CFIndex i = 0; i < n; i++) {
        CFDictionaryRef d = (CFDictionaryRef)CFArrayGetValueAtIndex(list, i);
        if (!d || CFGetTypeID(d) != CFDictionaryGetTypeID()) continue;
        CFNumberRef layer_ref = (CFNumberRef)CFDictionaryGetValue(d, kCGWindowLayer);
        int layer = 0;
        if (!layer_ref || !CFNumberGetValue(layer_ref, kCFNumberIntType, &layer) || layer != 0) {
            continue;
        }
        CFNumberRef pid_ref = (CFNumberRef)CFDictionaryGetValue(d, kCGWindowOwnerPID);
        int64_t owner_pid = 0;
        if (!pid_ref || !CFNumberGetValue(pid_ref, kCFNumberSInt64Type, &owner_pid)) {
            continue;
        }
        if ((pid_t)owner_pid == self_pid) continue;
        CFNumberRef wid_ref = (CFNumberRef)CFDictionaryGetValue(d, kCGWindowNumber);
        int64_t wid = 0;
        if (wid_ref && CFNumberGetValue(wid_ref, kCFNumberSInt64Type, &wid) && wid > 0) {
            found = (uint64_t)wid;
            break;
        }
    }
    CFRelease(list);
    return found;
}

/* Return the immutable CoreGraphics CGWindowID of the topmost normal-layer on-screen window
 * ONLY if it belongs to another process. If Emocon itself is still the topmost normal-layer
 * window, sets *out_is_self = true and returns 0 so CGEventPost never fires into Emocon! */
static uint64_t macos_frontmost_window_id_strict(bool *out_is_self) {
    if (out_is_self) *out_is_self = false;
    CFArrayRef list = CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
        kCGNullWindowID);
    if (!list) return 0;
    pid_t self_pid = getpid();
    CFIndex n = CFArrayGetCount(list);
    uint64_t found = 0;
    for (CFIndex i = 0; i < n; i++) {
        CFDictionaryRef d = (CFDictionaryRef)CFArrayGetValueAtIndex(list, i);
        if (!d || CFGetTypeID(d) != CFDictionaryGetTypeID()) continue;
        CFNumberRef layer_ref = (CFNumberRef)CFDictionaryGetValue(d, kCGWindowLayer);
        int layer = 0;
        if (!layer_ref || !CFNumberGetValue(layer_ref, kCFNumberIntType, &layer) || layer != 0) {
            continue;
        }
        CFNumberRef pid_ref = (CFNumberRef)CFDictionaryGetValue(d, kCGWindowOwnerPID);
        int64_t owner_pid = 0;
        if (!pid_ref || !CFNumberGetValue(pid_ref, kCFNumberSInt64Type, &owner_pid)) {
            continue;
        }
        if ((pid_t)owner_pid == self_pid) {
            if (out_is_self) *out_is_self = true;
            break;
        }
        CFNumberRef wid_ref = (CFNumberRef)CFDictionaryGetValue(d, kCGWindowNumber);
        int64_t wid = 0;
        if (wid_ref && CFNumberGetValue(wid_ref, kCFNumberSInt64Type, &wid) && wid > 0) {
            found = (uint64_t)wid;
        }
        break;
    }
    CFRelease(list);
    return found;
}

/* Authoritatively verify via macOS Accessibility that the actual keyboard-focused application
 * and window match target_token (and are neither Emocon nor a floating/system overlay panel). */
static bool macos_ax_verify_focused_window(uint64_t target_token) {
    if (!AXIsProcessTrusted() || target_token == 0 || target_token == EMOCON_TARGET_INVALID) {
        return false;
    }
    CFArrayRef win_info = CGWindowListCopyWindowInfo(
        kCGWindowListOptionIncludingWindow, (CGWindowID)target_token);
    if (!win_info || CFArrayGetCount(win_info) == 0) {
        if (win_info) CFRelease(win_info);
        return false;
    }
    CFDictionaryRef wd = (CFDictionaryRef)CFArrayGetValueAtIndex(win_info, 0);
    int64_t target_pid = 0;
    CGRect target_bounds = CGRectZero;
    bool have_meta = false;
    if (wd && CFGetTypeID(wd) == CFDictionaryGetTypeID()) {
        CFNumberRef pid_ref = (CFNumberRef)CFDictionaryGetValue(wd, kCGWindowOwnerPID);
        CFDictionaryRef b_ref = (CFDictionaryRef)CFDictionaryGetValue(wd, kCGWindowBounds);
        if (pid_ref && CFNumberGetValue(pid_ref, kCFNumberSInt64Type, &target_pid)
            && target_pid > 0 && (pid_t)target_pid != getpid()
            && b_ref && CFGetTypeID(b_ref) == CFDictionaryGetTypeID()
            && CGRectMakeWithDictionaryRepresentation(b_ref, &target_bounds)) {
            have_meta = true;
        }
    }
    CFRelease(win_info);
    if (!have_meta) return false;

    AXUIElementRef sys = AXUIElementCreateSystemWide();
    if (!sys) return false;
    CFTypeRef app_ref = NULL;
    AXError err = AXUIElementCopyAttributeValue(sys, kAXFocusedApplicationAttribute, &app_ref);
    CFRelease(sys);
    if (err != kAXErrorSuccess || !app_ref) {
        if (app_ref) CFRelease(app_ref);
        return false;
    }
    pid_t focused_pid = 0;
    bool ok = false;
    if (CFGetTypeID(app_ref) == AXUIElementGetTypeID()
        && AXUIElementGetPid((AXUIElementRef)app_ref, &focused_pid) == kAXErrorSuccess
        && focused_pid > 0 && focused_pid != getpid() && focused_pid == (pid_t)target_pid) {
        CFTypeRef win_ref = NULL;
        if (AXUIElementCopyAttributeValue((AXUIElementRef)app_ref, kAXFocusedWindowAttribute, &win_ref) == kAXErrorSuccess
            && win_ref && CFGetTypeID(win_ref) == AXUIElementGetTypeID()) {
            bool is_floating = false;
            CFTypeRef subrole_ref = NULL;
            if (AXUIElementCopyAttributeValue((AXUIElementRef)win_ref, kAXSubroleAttribute, &subrole_ref) == kAXErrorSuccess
                && subrole_ref) {
                if (CFGetTypeID(subrole_ref) == CFStringGetTypeID()) {
                    if (CFEqual(subrole_ref, kAXFloatingWindowSubrole)
                        || CFEqual(subrole_ref, kAXSystemFloatingWindowSubrole)) {
                        is_floating = true;
                    }
                }
                CFRelease(subrole_ref);
            }
            CFTypeRef pos_ref = NULL;
            CFTypeRef size_ref = NULL;
            CGPoint ax_pos = CGPointZero;
            CGSize ax_size = CGSizeZero;
            if (!is_floating
                && AXUIElementCopyAttributeValue((AXUIElementRef)win_ref, kAXPositionAttribute, &pos_ref) == kAXErrorSuccess
                && AXUIElementCopyAttributeValue((AXUIElementRef)win_ref, kAXSizeAttribute, &size_ref) == kAXErrorSuccess
                && pos_ref && size_ref
                && CFGetTypeID(pos_ref) == AXValueGetTypeID()
                && CFGetTypeID(size_ref) == AXValueGetTypeID()
                && AXValueGetValue((AXValueRef)pos_ref, kAXValueTypeCGPoint, &ax_pos)
                && AXValueGetValue((AXValueRef)size_ref, kAXValueTypeCGSize, &ax_size)) {
                double dx = fabs(ax_pos.x - target_bounds.origin.x);
                double dy = fabs(ax_pos.y - target_bounds.origin.y);
                double dw = fabs(ax_size.width - target_bounds.size.width);
                double dh = fabs(ax_size.height - target_bounds.size.height);
                if (dx <= 2.0 && dy <= 2.0 && dw <= 2.0 && dh <= 2.0) {
                    ok = true;
                }
            }
            if (pos_ref) CFRelease(pos_ref);
            if (size_ref) CFRelease(size_ref);
        }
        if (win_ref) CFRelease(win_ref);
    }
    CFRelease(app_ref);
    return ok;
}

int emocon_ibus_commit_for_target(const char *utf8_text, uint64_t target_token) {
    if (!utf8_text || !*utf8_text) return 0;
    if (target_token == EMOCON_TARGET_INVALID) return -1;
    if (emocon_delivery_disabled_for_test()) return 1;
    /* macOS direct insertion remains opt-in behind EMOCON_MACOS_EXPERIMENTAL_DIRECT=1 until
     * hardware-verified; when enabled, verify via BOTH CGWindowList AND Accessibility focus! */
    if (!macos_experimental_direct_enabled()) return 0;
    bool self_active = false;
    uint64_t cur = macos_frontmost_window_id_strict(&self_active);
    if (self_active || target_token == 0 || cur == 0 || cur != target_token
        || !macos_ax_verify_focused_window(target_token)) {
        return -1;
    }
    return emocon_ibus_commit(utf8_text) ? 1 : 0;
}

bool emocon_ibus_has_pending(void) { return false; }

void emocon_ibus_restore_sync(void) {}

uint64_t emocon_bridge_capture_target(void) {
    if (emocon_delivery_disabled_for_test()) return 0;
    uint64_t wid = macos_frontmost_other_window_id();
    return (wid != 0) ? wid : EMOCON_TARGET_INVALID;
}

uint64_t emocon_bridge_peek_target(void) {
    if (emocon_delivery_disabled_for_test()) return 0;
    uint64_t wid = macos_frontmost_other_window_id();
    return (wid != 0) ? wid : EMOCON_TARGET_INVALID;
}

uint64_t emocon_bridge_capture_online_target(void) {
    uint64_t tok = emocon_bridge_peek_target();
    return (tok == 0) ? EMOCON_TARGET_INVALID : tok;
}

bool emocon_bridge_focus_last(void) {
    return false;
}

bool emocon_bridge_paste_clipboard_for_target(uint64_t target_token) {
    if (emocon_delivery_disabled_for_test() || target_token == EMOCON_TARGET_INVALID) return false;
    if (!macos_experimental_direct_enabled()) return false;
    bool self_active = false;
    uint64_t cur = macos_frontmost_window_id_strict(&self_active);
    if (self_active || target_token == 0 || cur == 0 || cur != target_token
        || !macos_ax_verify_focused_window(target_token)) {
        return false;
    }
    return emocon_bridge_paste_clipboard();
}

bool emocon_bridge_copy_selection(void) { return false; }

bool emocon_bridge_paste_clipboard(void) {
    if (emocon_delivery_disabled_for_test()) return false;
    if (!AXIsProcessTrusted()) return false;
    CGEventSourceRef src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
    /* kVK_ANSI_V = 9 */
    CGEventRef down = CGEventCreateKeyboardEvent(src, (CGKeyCode)9, true);
    CGEventRef up = CGEventCreateKeyboardEvent(src, (CGKeyCode)9, false);
    bool ok = false;
    if (down && up) {
        CGEventSetFlags(down, kCGEventFlagMaskCommand);
        CGEventSetFlags(up, kCGEventFlagMaskCommand);
        CGEventPost(kCGHIDEventTap, down);
        CGEventPost(kCGHIDEventTap, up);
        ok = true;
    }
    if (down) CFRelease(down);
    if (up) CFRelease(up);
    if (src) CFRelease(src);
    return ok;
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
    return 0;
}

bool emocon_bridge_get_pointer_monitor(int *px, int *py, int *mx, int *my, int *mw, int *mh) {
    CGEventRef ev = CGEventCreate(NULL);
    if (!ev) return false;
    CGPoint pt = CGEventGetLocation(ev);
    CFRelease(ev);
    CGDirectDisplayID did = 0;
    uint32_t count = 0;
    if (CGGetDisplaysWithPoint(pt, 1, &did, &count) != kCGErrorSuccess || count == 0) {
        did = CGMainDisplayID();
    }
    CGRect bounds = CGDisplayBounds(did);
    if (bounds.size.width <= 0 || bounds.size.height <= 0) return false;
    if (px) *px = (int)pt.x;
    if (py) *py = (int)pt.y;
    if (mx) *mx = (int)bounds.origin.x;
    if (my) *my = (int)bounds.origin.y;
    if (mw) *mw = (int)bounds.size.width;
    if (mh) *mh = (int)bounds.size.height;
    return true;
}
