/* macOS platform backend for Emocon (experimental, compiled in CI).
 * Zero-clipboard Unicode insertion via CoreGraphics CGEventKeyboardSetUnicodeString. */
#include "emocon_ibus.h"
#include "emocon_x11.h"

#include <ApplicationServices/ApplicationServices.h>
#include <glib.h>
#include <stdlib.h>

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

bool emocon_ibus_commit(const char *utf8_text) {
    if (!utf8_text || !*utf8_text) return false;
    glong u16_len = 0;
    gunichar2 *u16 = g_utf8_to_utf16(utf8_text, -1, NULL, &u16_len, NULL);
    if (!u16 || u16_len <= 0) {
        g_free(u16);
        return false;
    }
    CGEventSourceRef src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
    CGEventRef down = CGEventCreateKeyboardEvent(src, 0, true);
    CGEventRef up = CGEventCreateKeyboardEvent(src, 0, false);
    if (down && up) {
        CGEventKeyboardSetUnicodeString(down, (UniCharCount)u16_len, (const UniChar *)u16);
        CGEventKeyboardSetUnicodeString(up, (UniCharCount)u16_len, (const UniChar *)u16);
        CGEventPost(kCGHIDEventTap, down);
        CGEventPost(kCGHIDEventTap, up);
    }
    if (down) CFRelease(down);
    if (up) CFRelease(up);
    if (src) CFRelease(src);
    g_free(u16);
    return true;
}

void emocon_ibus_restore_sync(void) {}

bool emocon_bridge_focus_last(void) {
    return false;
}

bool emocon_bridge_paste_clipboard(void) {
    return false;
}

bool emocon_bridge_get_pointer_monitor(int *px, int *py, int *mx, int *my, int *mw, int *mh) {
    (void)px; (void)py; (void)mx; (void)my; (void)mw; (void)mh;
    return false;
}
