/* Native libwayland-client zwp_virtual_keyboard_v1 backend for wlroots Wayland compositors
 * (Hyprland, Sway, River, Niri, Wayfire, LabWC). Zero external binaries required. */
#define _GNU_SOURCE

#include "emocon_wayland_vk.h"

#include <errno.h>
#include <glib.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

/* Standard wire protocol descriptors for virtual-keyboard-unstable-v1.xml */
static const struct wl_interface zwp_virtual_keyboard_v1_interface;

static const struct wl_interface *vk_types_create[] = {
    &wl_seat_interface,
    &zwp_virtual_keyboard_v1_interface,
};

static const struct wl_interface *vk_types_null[] = {
    NULL, NULL, NULL, NULL,
};

static const struct wl_message vk_manager_requests[] = {
    { "create_virtual_keyboard", "on", vk_types_create },
};

static const struct wl_interface zwp_virtual_keyboard_manager_v1_interface = {
    "zwp_virtual_keyboard_manager_v1", 1,
    1, vk_manager_requests,
    0, NULL,
};

static const struct wl_message vk_requests[] = {
    { "keymap", "uhu", vk_types_null },
    { "key", "uuu", vk_types_null },
    { "modifiers", "uuuu", vk_types_null },
    { "destroy", "", vk_types_null },
};

static const struct wl_interface zwp_virtual_keyboard_v1_interface = {
    "zwp_virtual_keyboard_v1", 1,
    4, vk_requests,
    0, NULL,
};

typedef struct {
    struct wl_seat *seat;
    struct wl_proxy *vk_mgr;
    bool has_seat;
    bool has_vk_mgr;
    bool bind_objects;
} WlVkBindState;

static void on_registry_global(
    void *data, struct wl_registry *reg, uint32_t name,
    const char *iface, uint32_t version)
{
    (void)version;
    WlVkBindState *st = (WlVkBindState *)data;
    if (!st || !iface) return;
    if (strcmp(iface, wl_seat_interface.name) == 0 && !st->has_seat) {
        st->has_seat = true;
        if (st->bind_objects) {
            st->seat = (struct wl_seat *)wl_registry_bind(reg, name, &wl_seat_interface, 1);
        }
    } else if (strcmp(iface, "zwp_virtual_keyboard_manager_v1") == 0 && !st->has_vk_mgr) {
        st->has_vk_mgr = true;
        if (st->bind_objects) {
            st->vk_mgr = (struct wl_proxy *)wl_registry_bind(
                reg, name, &zwp_virtual_keyboard_manager_v1_interface, 1);
        }
    }
}

static void on_registry_global_remove(void *data, struct wl_registry *reg, uint32_t name) {
    (void)data; (void)reg; (void)name;
}

static const struct wl_registry_listener g_reg_listener = {
    on_registry_global,
    on_registry_global_remove,
};

static uint32_t monotonic_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

static int make_keymap_fd(const char *data, size_t len) {
    if (!data || len == 0) return -1;
    int fd = -1;
#ifdef MFD_CLOEXEC
    fd = memfd_create("emocon-xkb-keymap", MFD_CLOEXEC);
#endif
    if (fd < 0) {
        char *tmp_path = NULL;
        fd = g_file_open_tmp("emocon-xkb-XXXXXX", &tmp_path, NULL);
        if (tmp_path) {
            unlink(tmp_path);
            g_free(tmp_path);
        }
        if (fd < 0) return -1;
    }
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(fd, data + off, len - off);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            close(fd);
            return -1;
        }
        off += (size_t)w;
    }
    if (lseek(fd, 0, SEEK_SET) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static struct wl_proxy *vk_create(struct wl_proxy *mgr, struct wl_seat *seat) {
    return wl_proxy_marshal_flags(
        mgr, 0, &zwp_virtual_keyboard_v1_interface,
        wl_proxy_get_version(mgr), 0, seat, NULL);
}

static void vk_send_keymap(struct wl_proxy *vk, int fd, uint32_t size) {
    wl_proxy_marshal_flags(
        vk, 0, NULL, wl_proxy_get_version(vk), 0,
        (uint32_t)WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, size);
}

static void vk_send_key(struct wl_proxy *vk, uint32_t ts, uint32_t key, uint32_t state) {
    wl_proxy_marshal_flags(vk, 1, NULL, wl_proxy_get_version(vk), 0, ts, key, state);
}

static void vk_send_modifiers(
    struct wl_proxy *vk, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group)
{
    wl_proxy_marshal_flags(
        vk, 2, NULL, wl_proxy_get_version(vk), 0, depressed, latched, locked, group);
}

static void vk_destroy(struct wl_proxy *vk) {
    wl_proxy_marshal_flags(vk, 3, NULL, wl_proxy_get_version(vk), WL_MARSHAL_FLAG_DESTROY);
}

static void append_keysym_for_cp(GString *out, gunichar cp) {
    if (cp == '\n' || cp == '\r') {
        g_string_append(out, "Return");
    } else if (cp == '\t') {
        g_string_append(out, "Tab");
    } else if (cp <= 0xFFFFU) {
        g_string_append_printf(out, "U%04X", (unsigned int)cp);
    } else {
        g_string_append_printf(out, "U%06X", (unsigned int)cp);
    }
}

bool emocon_wayland_vk_probe(void) {
    const char *wl = getenv("WAYLAND_DISPLAY");
    if (!wl || !*wl) return false;
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return false;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    if (!reg) {
        wl_display_disconnect(dpy);
        return false;
    }
    WlVkBindState st;
    memset(&st, 0, sizeof(st));
    st.bind_objects = false;
    wl_registry_add_listener(reg, &g_reg_listener, &st);
    int rc = wl_display_roundtrip(dpy);
    wl_registry_destroy(reg);
    wl_display_disconnect(dpy);
    return (rc >= 0) && st.has_seat && st.has_vk_mgr;
}

bool emocon_wayland_vk_type_utf8(const char *utf8_text) {
    if (!utf8_text || !*utf8_text) return false;
    const char *wl = getenv("WAYLAND_DISPLAY");
    if (!wl || !*wl) return false;
    if (!g_utf8_validate(utf8_text, -1, NULL)) return false;

    /* Collect codepoints (cap at 4096 so very long snippets use instant clipboard paste). */
    GArray *cps = g_array_new(FALSE, FALSE, sizeof(gunichar));
    for (const char *p = utf8_text; *p; p = g_utf8_next_char(p)) {
        gunichar cp = g_utf8_get_char(p);
        if (cp == 0) continue;
        /* Collapse CRLF to a single Return */
        if (cp == '\r' && p[1] == '\n') continue;
        if (cp < 0x20U && cp != '\n' && cp != '\r' && cp != '\t') continue;
        if (cps->len >= 4096U) {
            g_array_free(cps, TRUE);
            return false;
        }
        g_array_append_val(cps, cp);
    }
    if (cps->len == 0) {
        g_array_free(cps, TRUE);
        return false;
    }

    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) {
        g_array_free(cps, TRUE);
        return false;
    }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    WlVkBindState st;
    memset(&st, 0, sizeof(st));
    st.bind_objects = true;
    wl_registry_add_listener(reg, &g_reg_listener, &st);
    if (wl_display_roundtrip(dpy) < 0 || !st.seat || !st.vk_mgr) {
        if (st.vk_mgr) wl_proxy_destroy(st.vk_mgr);
        if (st.seat) wl_seat_destroy(st.seat);
        wl_registry_destroy(reg);
        wl_display_disconnect(dpy);
        g_array_free(cps, TRUE);
        return false;
    }

    struct wl_proxy *vk = vk_create(st.vk_mgr, st.seat);
    if (!vk) {
        wl_proxy_destroy(st.vk_mgr);
        wl_seat_destroy(st.seat);
        wl_registry_destroy(reg);
        wl_display_disconnect(dpy);
        g_array_free(cps, TRUE);
        return false;
    }

    /* Emit in batches of up to 240 unique codepoints (XKB keycodes 9..248 -> evdev 1..240). */
    bool ok = true;
    guint pos = 0;
    while (pos < cps->len && ok) {
        gunichar uniq[240];
        uint32_t uniq_n = 0;
        guint batch_end = pos;
        while (batch_end < cps->len) {
            gunichar cp = g_array_index(cps, gunichar, batch_end);
            bool found = false;
            for (uint32_t u = 0; u < uniq_n; u++) {
                if (uniq[u] == cp) { found = true; break; }
            }
            if (!found) {
                if (uniq_n >= 240U) break;
                uniq[uniq_n++] = cp;
            }
            batch_end++;
        }

        GString *km = g_string_sized_new(256 + (gsize)uniq_n * 32U);
        g_string_append_printf(
            km,
            "xkb_keymap {\n"
            "  xkb_keycodes \"(unnamed)\" {\n"
            "    minimum = 8;\n"
            "    maximum = %u;\n",
            (unsigned int)(8U + uniq_n + 1U));
        for (uint32_t u = 0; u < uniq_n; u++) {
            g_string_append_printf(km, "    <K%02X> = %u;\n", (unsigned int)(u + 1U), (unsigned int)(u + 9U));
        }
        g_string_append(
            km,
            "  };\n"
            "  xkb_types \"(unnamed)\" { include \"complete\" };\n"
            "  xkb_compatibility \"(unnamed)\" { include \"complete\" };\n"
            "  xkb_symbols \"(unnamed)\" {\n");
        for (uint32_t u = 0; u < uniq_n; u++) {
            g_string_append_printf(km, "    key <K%02X> { [ ", (unsigned int)(u + 1U));
            append_keysym_for_cp(km, uniq[u]);
            g_string_append(km, " ] };\n");
        }
        g_string_append(km, "  };\n};\n");

        size_t km_sz = km->len + 1U;
        int fd = make_keymap_fd(km->str, km_sz);
        g_string_free(km, TRUE);
        if (fd < 0) {
            ok = false;
            break;
        }
        vk_send_keymap(vk, fd, (uint32_t)km_sz);
        close(fd);
        vk_send_modifiers(vk, 0, 0, 0, 0);

        uint32_t ts = monotonic_ms();
        for (guint i = pos; i < batch_end; i++) {
            gunichar cp = g_array_index(cps, gunichar, i);
            uint32_t ev_key = 0;
            for (uint32_t u = 0; u < uniq_n; u++) {
                if (uniq[u] == cp) { ev_key = u + 1U; break; }
            }
            if (ev_key == 0) continue;
            vk_send_key(vk, ts, ev_key, 1U);
            vk_send_key(vk, ts, ev_key, 0U);
        }
        if (wl_display_roundtrip(dpy) < 0) {
            ok = false;
            break;
        }
        pos = batch_end;
    }

    vk_destroy(vk);
    wl_display_roundtrip(dpy);
    wl_proxy_destroy(st.vk_mgr);
    wl_seat_destroy(st.seat);
    wl_registry_destroy(reg);
    wl_display_disconnect(dpy);
    g_array_free(cps, TRUE);
    return ok;
}

bool emocon_wayland_vk_paste_ctrl_v(void) {
    const char *wl = getenv("WAYLAND_DISPLAY");
    if (!wl || !*wl) return false;
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return false;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    WlVkBindState st;
    memset(&st, 0, sizeof(st));
    st.bind_objects = true;
    wl_registry_add_listener(reg, &g_reg_listener, &st);
    if (wl_display_roundtrip(dpy) < 0 || !st.seat || !st.vk_mgr) {
        if (st.vk_mgr) wl_proxy_destroy(st.vk_mgr);
        if (st.seat) wl_seat_destroy(st.seat);
        wl_registry_destroy(reg);
        wl_display_disconnect(dpy);
        return false;
    }

    struct wl_proxy *vk = vk_create(st.vk_mgr, st.seat);
    if (!vk) {
        wl_proxy_destroy(st.vk_mgr);
        wl_seat_destroy(st.seat);
        wl_registry_destroy(reg);
        wl_display_disconnect(dpy);
        return false;
    }

    static const char CTRL_V_KEYMAP[] =
        "xkb_keymap {\n"
        "  xkb_keycodes \"(unnamed)\" {\n"
        "    minimum = 8;\n"
        "    maximum = 255;\n"
        "    <LCTL> = 37;\n"
        "    <AB04> = 55;\n"
        "  };\n"
        "  xkb_types \"(unnamed)\" { include \"complete\" };\n"
        "  xkb_compatibility \"(unnamed)\" { include \"complete\" };\n"
        "  xkb_symbols \"(unnamed)\" {\n"
        "    key <LCTL> { [ Control_L ] };\n"
        "    key <AB04> { [ v, V ] };\n"
        "    modifier_map Control { <LCTL> };\n"
        "  };\n"
        "};\n";

    size_t km_sz = sizeof(CTRL_V_KEYMAP);
    int fd = make_keymap_fd(CTRL_V_KEYMAP, km_sz);
    bool ok = false;
    if (fd >= 0) {
        vk_send_keymap(vk, fd, (uint32_t)km_sz);
        close(fd);
        uint32_t ts = monotonic_ms();
        /* evdev 29 = KEY_LEFTCTRL, evdev 47 = KEY_V, XKB Control mask = 1<<2 (4) */
        vk_send_key(vk, ts, 29U, 1U);
        vk_send_modifiers(vk, 4U, 0U, 0U, 0U);
        vk_send_key(vk, ts, 47U, 1U);
        vk_send_key(vk, ts, 47U, 0U);
        vk_send_key(vk, ts, 29U, 0U);
        vk_send_modifiers(vk, 0U, 0U, 0U, 0U);
        ok = (wl_display_roundtrip(dpy) >= 0);
    }

    vk_destroy(vk);
    wl_display_roundtrip(dpy);
    wl_proxy_destroy(st.vk_mgr);
    wl_seat_destroy(st.seat);
    wl_registry_destroy(reg);
    wl_display_disconnect(dpy);
    return ok;
}
