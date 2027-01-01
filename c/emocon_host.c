/* Lean GTK4 + libadwaita host driven by Blood's in-memory event loop.
 * All catalog, search, config, skin-tone, and layout logic run in Blood against
 * cached RAM state; this file owns only GTK widgets, X11/IBus delivery, and window lifecycle. */
#include "emocon_internal.h"
#include <png.h>
#include <setjmp.h>

#include <errno.h>
#include <inttypes.h>

#ifdef __linux__
#include <dirent.h>
#include <fcntl.h>
#include <gio/gunixfdlist.h>
#include <glib-unix.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#elif defined(_WIN32)
#include <process.h>
#include <wchar.h>
#include <windows.h>
#endif
#include <glib/gstdio.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long host_current_pid(void) {
#ifdef _WIN32
    return (unsigned long)_getpid();
#else
    return (unsigned long)getpid();
#endif
}

static bool host_c_is_abs(const char *p) {
    if (!p || !*p) return false;
#ifdef _WIN32
    if (p[0] == '/' || p[0] == '\\') return true;
    return (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':' && (p[2] == '/' || p[2] == '\\'));
#else
    return p[0] == '/';
#endif
}

static char *host_storage_subdir(const char *xdg_env, const char *win_env, const char *sub1, const char *sub2, const char *leaf) {
    const char *xdg = g_getenv(xdg_env);
    if (host_c_is_abs(xdg)) {
        return leaf ? g_build_filename(xdg, "emocon", leaf, NULL) : g_build_filename(xdg, "emocon", NULL);
    }
#ifdef _WIN32
    if (win_env) {
        const char *wv = g_getenv(win_env);
        if (host_c_is_abs(wv)) {
            return leaf ? g_build_filename(wv, "emocon", leaf, NULL) : g_build_filename(wv, "emocon", NULL);
        }
    }
#else
    (void)win_env;
#endif
    if (sub2) {
        return leaf
            ? g_build_filename(g_get_home_dir(), sub1, sub2, "emocon", leaf, NULL)
            : g_build_filename(g_get_home_dir(), sub1, sub2, "emocon", NULL);
    }
    return leaf
        ? g_build_filename(g_get_home_dir(), sub1, "emocon", leaf, NULL)
        : g_build_filename(g_get_home_dir(), sub1, "emocon", NULL);
}

const char *EMOJI_CATS[6] = {
    "Smiley faces and animals",
    "People",
    "Celebrations and objects",
    "Food and plants",
    "Transportation and places",
    "Symbols"
};

/* ---- Command queue (C -> Blood in-memory loop) ---- */

void emocon_queue_cmd(AppCtx *ctx, const char *cmd) {
    if (!ctx || !cmd || !*cmd) return;
    g_queue_push_tail(&ctx->cmd_queue, g_strdup(cmd));
    g_main_context_wakeup(NULL);
}

char *emocon_escape_tsv(const char *s) {
    GString *out = g_string_new("");
    if (s) {
        for (const char *p = s; *p; p++) {
            if (*p == '\\') g_string_append(out, "\\\\");
            else if (*p == '\n') g_string_append(out, "\\n");
            else if (*p == '\r') g_string_append(out, "\\r");
            else if (*p == '\t') g_string_append(out, "\\t");
            else g_string_append_c(out, *p);
        }
    }
    return g_string_free(out, FALSE);
}

char *emocon_unescape_tsv(const char *s) {
    GString *out = g_string_new("");
    if (s) {
        for (const char *p = s; *p; p++) {
            if (*p == '\\' && p[1]) {
                if (p[1] == 'n') { g_string_append_c(out, '\n'); p++; continue; }
                if (p[1] == 'r') { g_string_append_c(out, '\r'); p++; continue; }
                if (p[1] == 't') { g_string_append_c(out, '\t'); p++; continue; }
                if (p[1] == '\\') { g_string_append_c(out, '\\'); p++; continue; }
            }
            g_string_append_c(out, *p);
        }
    }
    return g_string_free(out, FALSE);
}

void emocon_utf8_truncate(char *buf, size_t max_bytes) {
    if (!buf || max_bytes == 0) return;
    size_t len = strnlen(buf, max_bytes);
    buf[len] = '\0';
    /* Back up past any incomplete trailing UTF-8 sequence */
    size_t i = len;
    while (i > 0 && ((unsigned char)buf[i - 1] & 0xC0) == 0x80) {
        i--;
    }
    if (i > 0) {
        unsigned char lead = (unsigned char)buf[i - 1];
        size_t need = 1;
        if ((lead & 0x80) == 0) need = 1;
        else if ((lead & 0xE0) == 0xC0) need = 2;
        else if ((lead & 0xF0) == 0xE0) need = 3;
        else if ((lead & 0xF8) == 0xF0) need = 4;
        else { buf[i - 1] = '\0'; return; }
        if ((i - 1) + need > len) {
            buf[i - 1] = '\0';
        }
    }
}

void emocon_queue_cmdf(AppCtx *ctx, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char *s = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    if (s) {
        g_queue_push_tail(&ctx->cmd_queue, s);
        g_main_context_wakeup(NULL);
    }
}

void emocon_set_setting(AppCtx *ctx, const char *k, const char *v) {
    emocon_queue_cmdf(ctx, "SET\t%s\t%s", k, v);
}

void emocon_clear_nav_cells(AppCtx *ctx) {
    if (!ctx || !ctx->nav_cells) return;
    if (ctx->sel_idx >= 0 && ctx->sel_idx < (int)ctx->nav_cells->len) {
        GtkWidget *old_w = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, ctx->sel_idx));
        if (old_w) gtk_widget_remove_css_class(old_w, "emocon-cell-selected");
    }
    g_ptr_array_set_size(ctx->nav_cells, 0);
    ctx->sel_idx = -1;
}

void emocon_clear_thumb_cache(AppCtx *ctx) {
    if (!ctx || !ctx->thumb_tex_cache) return;
    g_hash_table_remove_all(ctx->thumb_tex_cache);
}

static GdkTexture *get_scaled_thumb_texture(AppCtx *ctx, const char *path, int max_w, int max_h) {
    if (!ctx || !path || !*path) return NULL;
    if (ctx->thumb_tex_cache) {
        GdkTexture *hit = (GdkTexture *)g_hash_table_lookup(ctx->thumb_tex_cache, path);
        if (hit) return g_object_ref(hit);
    }
    GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(path, max_w, max_h, TRUE, NULL);
    if (!pb) return NULL;
    int w = gdk_pixbuf_get_width(pb);
    int h = gdk_pixbuf_get_height(pb);
    int rs = gdk_pixbuf_get_rowstride(pb);
    bool has_a = gdk_pixbuf_get_has_alpha(pb);
    int nch = gdk_pixbuf_get_n_channels(pb);
    int bps = gdk_pixbuf_get_bits_per_sample(pb);
    GdkTexture *tex = NULL;
    if (w > 0 && h > 0 && rs > 0 && bps == 8 && nch == (has_a ? 4 : 3)) {
        GBytes *bytes = gdk_pixbuf_read_pixel_bytes(pb);
        if (bytes) {
            tex = gdk_memory_texture_new(
                w, h, has_a ? GDK_MEMORY_R8G8B8A8 : GDK_MEMORY_R8G8B8, bytes, (gsize)rs);
            g_bytes_unref(bytes);
        }
    }
    g_object_unref(pb);
    if (!tex) return NULL;
    if (!ctx->thumb_tex_cache) {
        ctx->thumb_tex_cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
    }
    if (g_hash_table_size(ctx->thumb_tex_cache) >= 48) {
        g_hash_table_remove_all(ctx->thumb_tex_cache);
    }
    g_hash_table_replace(ctx->thumb_tex_cache, g_strdup(path), g_object_ref(tex));
    return tex;
}

void emocon_request_view(AppCtx *ctx, bool preserve_scroll) {
    char *ec = emocon_escape_tsv(ctx->active_cat);
    char *eq = emocon_escape_tsv(ctx->query);
    emocon_queue_cmdf(ctx, "VIEW\t%s\t%s\t%s\t%d", ctx->page, ec, eq, preserve_scroll ? 1 : 0);
    g_free(ec);
    g_free(eq);
}

void emocon_request_recents(AppCtx *ctx) {
    emocon_queue_cmd(ctx, "RECENTS");
}

void emocon_request_chips(AppCtx *ctx, const char *page) {
    emocon_queue_cmdf(ctx, "CHIPS\t%s", page);
}

void emocon_clear_box(GtkWidget *box) {
    GtkWidget *c = gtk_widget_get_first_child(box);
    while (c) {
        GtkWidget *next = gtk_widget_get_next_sibling(c);
        gtk_box_remove(GTK_BOX(box), c);
        c = next;
    }
}

/* ---- Config & Theme ---- */

void emocon_parse_config_kv(AppCtx *ctx, const char *kv_in) {
    snprintf(ctx->theme, sizeof(ctx->theme), "dark");
    snprintf(ctx->density, sizeof(ctx->density), "normal");
    snprintf(ctx->accent, sizeof(ctx->accent), "crimson");
    snprintf(ctx->placement_mode, sizeof(ctx->placement_mode), "cursor");
    snprintf(ctx->placement_desc, sizeof(ctx->placement_desc), "Open below pointer on active monitor");
    ctx->recents_expanded = true;
    ctx->close_on_pick = false;
    ctx->close_on_enter = true;
    ctx->always_on_top = true;
#ifdef __APPLE__
    ctx->keep_in_background = false;
#else
    ctx->keep_in_background = true;
#endif
    ctx->start_on_login = false;
    ctx->start_hidden = false;
    ctx->gnome_session = true;
    ctx->snips_hotkey_enabled = true;
    g_strlcpy(ctx->snips_default_tab, "last", sizeof(ctx->snips_default_tab));
    g_strlcpy(ctx->snips_last_cat, "Inbox", sizeof(ctx->snips_last_cat));
    ctx->clipboard_enabled = true;
    ctx->clipboard_clear_on_startup = false;
    ctx->clipboard_auto_gif_url = false;
    ctx->strip_markdown_paste = false;
    ctx->clipboard_notice_seen = false;
    ctx->gnome_login_tip_seen = false;
    snprintf(ctx->gif_paste_mode, sizeof(ctx->gif_paste_mode), "file");
    snprintf(ctx->gif_animate_mode, sizeof(ctx->gif_animate_mode), "visible");
    ctx->gif_restore_clipboard = true;
    snprintf(ctx->gif_provider, sizeof(ctx->gif_provider), "klipy");
    snprintf(ctx->gif_draft_provider, sizeof(ctx->gif_draft_provider), "klipy");
    ctx->klipy_key_saved = false;
    ctx->giphy_key_saved = false;
    ctx->legacy_gif_key_pending = false;
    ctx->config_read_only = false;
    ctx->gif_index_damaged = false;
    ctx->clip_index_damaged = false;
    ctx->gnome_login_tip_ok = false;
    g_free(ctx->config_recovery_msg);
    ctx->config_recovery_msg = NULL;
    g_free(ctx->config_status_msg);
    ctx->config_status_msg = NULL;
    snprintf(ctx->gif_content_filter, sizeof(ctx->gif_content_filter), "medium");
    ctx->recent_limit = 24;
    ctx->tone_index = 0;
    ctx->panel_w = 360;
    ctx->panel_h = 400;
    ctx->has_saved_pos = false;
    bool got_x = false, got_y = false;

    char *dup = g_strdup(kv_in ? kv_in : "");
    char *saveptr = NULL;
    for (char *line = strtok_r(dup, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *k = line, *v = eq + 1;
        if (strcmp(k, "theme") == 0) snprintf(ctx->theme, sizeof(ctx->theme), "%s", v);
        else if (strcmp(k, "density") == 0) snprintf(ctx->density, sizeof(ctx->density), "%s", v);
        else if (strcmp(k, "accent") == 0) snprintf(ctx->accent, sizeof(ctx->accent), "%s", v);
        else if (strcmp(k, "placement_mode") == 0) snprintf(ctx->placement_mode, sizeof(ctx->placement_mode), "%s", v);
        else if (strcmp(k, "placement_desc") == 0) snprintf(ctx->placement_desc, sizeof(ctx->placement_desc), "%s", v);
        else if (strcmp(k, "recents_expanded") == 0) ctx->recents_expanded = (strcmp(v, "1") == 0);
        else if (strcmp(k, "close_on_pick") == 0) ctx->close_on_pick = (strcmp(v, "1") == 0);
        else if (strcmp(k, "close_on_enter") == 0) ctx->close_on_enter = (strcmp(v, "1") == 0);
        else if (strcmp(k, "always_on_top") == 0) ctx->always_on_top = (strcmp(v, "1") == 0);
#ifdef __APPLE__
        else if (strcmp(k, "keep_in_background") == 0) ctx->keep_in_background = false;
#else
        else if (strcmp(k, "keep_in_background") == 0) ctx->keep_in_background = (strcmp(v, "1") == 0);
#endif
        else if (strcmp(k, "start_on_login") == 0) ctx->start_on_login = (strcmp(v, "1") == 0);
        else if (strcmp(k, "start_hidden") == 0) ctx->start_hidden = (strcmp(v, "1") == 0);
        else if (strcmp(k, "gnome_session") == 0) ctx->gnome_session = (strcmp(v, "1") == 0);
        else if (strcmp(k, "snips_hotkey_enabled") == 0) ctx->snips_hotkey_enabled = (strcmp(v, "1") == 0);
        else if (strcmp(k, "clipboard_limit") == 0) ctx->clipboard_limit = g_ascii_strtoull(v, NULL, 10);
        else if (strcmp(k, "clipboard_max_bytes") == 0) ctx->clipboard_max_bytes = g_ascii_strtoull(v, NULL, 10);
        else if (strcmp(k, "clipboard_archive_days") == 0) ctx->clipboard_archive_days = g_ascii_strtoull(v, NULL, 10);
        else if (strcmp(k, "clipboard_archive_delete_days") == 0) ctx->clipboard_archive_delete_days = g_ascii_strtoull(v, NULL, 10);
        else if (strcmp(k, "private_copy_hotkey_enabled") == 0) ctx->private_copy_hotkey_enabled = (strcmp(v, "1") == 0);
        else if (strcmp(k, "snips_default_tab") == 0) {
            if (!strcmp(v, "last") || !strcmp(v, "inbox") || !strcmp(v, "all") || !strcmp(v, "clipboard"))
                g_strlcpy(ctx->snips_default_tab, v, sizeof(ctx->snips_default_tab));
        }
        else if (strcmp(k, "snips_last_cat") == 0) {
            char *cat = emocon_unescape_tsv(v);
            g_strlcpy(ctx->snips_last_cat, strlen(cat) < sizeof(ctx->snips_last_cat) &&
                *cat && g_ascii_strcasecmp(cat, "Trash") && g_ascii_strcasecmp(cat, "General")
                && g_ascii_strcasecmp(cat, "Inbox") ? cat : "Inbox", sizeof(ctx->snips_last_cat));
            g_free(cat);
        }
        else if (strcmp(k, "start_page") == 0) {
            if (strcmp(v, "emoji") == 0 || strcmp(v, "kaomoji") == 0 || strcmp(v, "symbols") == 0
                || strcmp(v, "gifs") == 0 || strcmp(v, "snippets") == 0) {
                snprintf(ctx->page, sizeof(ctx->page), "%s", v);
                if (strcmp(v, "emoji") == 0) snprintf(ctx->active_cat, sizeof(ctx->active_cat), "%s", EMOJI_CATS[0]);
                else snprintf(ctx->active_cat, sizeof(ctx->active_cat), "All");
            }
        }
        else if (strcmp(k, "clipboard_enabled") == 0) ctx->clipboard_enabled = (strcmp(v, "1") == 0);
        else if (strcmp(k, "clipboard_clear_on_startup") == 0) ctx->clipboard_clear_on_startup = (strcmp(v, "1") == 0);
        else if (strcmp(k, "clipboard_auto_gif_url") == 0) ctx->clipboard_auto_gif_url = (strcmp(v, "1") == 0);
        else if (strcmp(k, "strip_markdown_paste") == 0) ctx->strip_markdown_paste = (strcmp(v, "1") == 0);
        else if (strcmp(k, "clipboard_notice_seen") == 0) ctx->clipboard_notice_seen = (strcmp(v, "1") == 0);
        else if (strcmp(k, "gnome_login_tip_seen") == 0) ctx->gnome_login_tip_seen = (strcmp(v, "1") == 0);
        else if (strcmp(k, "gif_paste_mode") == 0) snprintf(ctx->gif_paste_mode, sizeof(ctx->gif_paste_mode), "%s", v);
        else if (strcmp(k, "gif_animate_mode") == 0) snprintf(ctx->gif_animate_mode, sizeof(ctx->gif_animate_mode), "%s", v);
        else if (strcmp(k, "gif_restore_clipboard") == 0) ctx->gif_restore_clipboard = (strcmp(v, "1") == 0);
        else if (strcmp(k, "gif_provider") == 0) {
            snprintf(ctx->gif_provider, sizeof(ctx->gif_provider), "%s", v);
            snprintf(ctx->gif_draft_provider, sizeof(ctx->gif_draft_provider), "%s", v);
        }
        else if (strcmp(k, "klipy_key_saved") == 0) ctx->klipy_key_saved = (strcmp(v, "1") == 0);
        else if (strcmp(k, "giphy_key_saved") == 0) ctx->giphy_key_saved = (strcmp(v, "1") == 0);
        else if (strcmp(k, "legacy_gif_key_pending") == 0) ctx->legacy_gif_key_pending = (strcmp(v, "1") == 0);
        else if (strcmp(k, "gif_content_filter") == 0) snprintf(ctx->gif_content_filter, sizeof(ctx->gif_content_filter), "%s", v);
        else if (strcmp(k, "recent_limit") == 0) ctx->recent_limit = atoi(v);
        else if (strcmp(k, "tone_index") == 0) ctx->tone_index = atoi(v);
        else if (strcmp(k, "window_w") == 0) ctx->panel_w = atoi(v);
        else if (strcmp(k, "window_h") == 0) ctx->panel_h = atoi(v);
        else if (strcmp(k, "window_x") == 0) { ctx->saved_x = atoi(v); got_x = true; }
        else if (strcmp(k, "window_y") == 0) { ctx->saved_y = atoi(v); got_y = true; }
        else if (strcmp(k, "config_read_only") == 0) ctx->config_read_only = (strcmp(v, "1") == 0);
        else if (strcmp(k, "gif_index_damaged") == 0) ctx->gif_index_damaged = (strcmp(v, "1") == 0);
        else if (strcmp(k, "clip_index_damaged") == 0) ctx->clip_index_damaged = (strcmp(v, "1") == 0);
        else if (strcmp(k, "gnome_login_tip_ok") == 0) ctx->gnome_login_tip_ok = (strcmp(v, "1") == 0);
        else if (strcmp(k, "config_recovery_msg") == 0) {
            g_free(ctx->config_recovery_msg);
            ctx->config_recovery_msg = emocon_unescape_tsv(v);
        }
        else if (strcmp(k, "config_status_msg") == 0) {
            g_free(ctx->config_status_msg);
            ctx->config_status_msg = emocon_unescape_tsv(v);
        }
        else if (strcmp(k, "clip_dir") == 0) {
            g_free(ctx->clip_dir);
            ctx->clip_dir = emocon_unescape_tsv(v);
        }
        else if (strcmp(k, "gif_dir") == 0) {
            g_free(ctx->gif_dir);
            ctx->gif_dir = emocon_unescape_tsv(v);
        }
        else if (strcmp(k, "gif_cache_dir") == 0) {
            g_free(ctx->gif_cache_dir);
            ctx->gif_cache_dir = emocon_unescape_tsv(v);
        }
    }
    g_free(dup);
    ctx->has_saved_pos = (got_x && got_y);
    ctx->last_saved_w = ctx->panel_w;
    ctx->last_saved_h = ctx->panel_h;
    emocon_settings_sync_ui(ctx);
}

void emocon_apply_theme(AppCtx *ctx) {
    AdwStyleManager *sm = adw_style_manager_get_default();
    bool is_dark = true;
    if (strcmp(ctx->theme, "light") == 0) {
        adw_style_manager_set_color_scheme(sm, ADW_COLOR_SCHEME_FORCE_LIGHT);
        is_dark = false;
    } else if (strcmp(ctx->theme, "system") == 0) {
        adw_style_manager_set_color_scheme(sm, ADW_COLOR_SCHEME_DEFAULT);
        is_dark = adw_style_manager_get_dark(sm);
    } else {
        adw_style_manager_set_color_scheme(sm, ADW_COLOR_SCHEME_FORCE_DARK);
        is_dark = true;
    }
    ctx->is_dark = is_dark;
    if (is_dark) {
        gtk_widget_add_css_class(ctx->win, "dark");
        gtk_widget_remove_css_class(ctx->win, "light");
    } else {
        gtk_widget_add_css_class(ctx->win, "light");
        gtk_widget_remove_css_class(ctx->win, "dark");
    }
    const char *dcls[3] = { "density-compact", "density-normal", "density-large" };
    for (int i = 0; i < 3; i++) gtk_widget_remove_css_class(ctx->win, dcls[i]);
    char dbuf[32];
    snprintf(dbuf, sizeof(dbuf), "density-%s", ctx->density[0] ? ctx->density : "normal");
    gtk_widget_add_css_class(ctx->win, dbuf);

    const char *acls[5] = { "accent-crimson", "accent-blue", "accent-purple", "accent-green", "accent-amber" };
    for (int i = 0; i < 5; i++) gtk_widget_remove_css_class(ctx->win, acls[i]);
    char abuf[32];
    snprintf(abuf, sizeof(abuf), "accent-%s", ctx->accent[0] ? ctx->accent : "crimson");
    gtk_widget_add_css_class(ctx->win, abuf);
    emocon_redraw_tone_swatches(ctx);
}

void emocon_sync_cols_for_width(AppCtx *ctx, int w) {
    uint64_t dcode = 0;
    if (strcmp(ctx->density, "compact") == 0) dcode = 1;
    else if (strcmp(ctx->density, "large") == 0) dcode = 2;
    uint64_t packed = emocon_blood_grid_cols_density((uint64_t)(w > 0 ? w : 360), dcode);
    ctx->emoji_cols = (int)((packed >> 16) & 0xFF);
    ctx->kao_cols = (int)((packed >> 8) & 0xFF);
    ctx->sym_cols = (int)(packed & 0xFF);
    ctx->gif_cols = (int)emocon_blood_gif_cols((uint64_t)(w > 0 ? w : 360));
}

unsigned long emocon_get_window_xid(AppCtx *ctx) {
    GdkSurface *surf = gtk_native_get_surface(GTK_NATIVE(ctx->win));
#ifdef __linux__
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    if (surf && GDK_IS_X11_SURFACE(surf)) {
        return (unsigned long)gdk_x11_surface_get_xid(surf);
    }
    G_GNUC_END_IGNORE_DEPRECATIONS
#elif defined(_WIN32)
    if (surf && GDK_IS_WIN32_SURFACE(surf)) {
        return (unsigned long)(uintptr_t)gdk_win32_surface_get_handle(surf);
    }
#else
    (void)surf;
#endif
    return ctx->xid;
}

void emocon_activate_window_for_typing(AppCtx *ctx, guint32 ev_time) {
    ctx->search_active = true;
    unsigned long xid = emocon_get_window_xid(ctx);
    if (xid) {
        ctx->xid = xid;
        emocon_x11_set_accept_input(xid, true);
        emocon_x11_activate_window(xid, ev_time);
    }
}

void emocon_on_entry_click_focus(GtkGestureClick *g, int n_press, double x, double y, gpointer data) {
    (void)n_press; (void)x; (void)y;
    AppCtx *ctx = (AppCtx *)data;
    emocon_activate_window_for_typing(ctx, gtk_event_controller_get_current_event_time(GTK_EVENT_CONTROLLER(g)));
    GtkWidget *w = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(g));
    if (w) gtk_widget_grab_focus(w);
}

/* ---- Zero-clipboard IBus text delivery ---- */

typedef struct {
    AppCtx *ctx;
    char *text;
    bool should_close;
    guint source_id;
    uint64_t target_token;
    uint64_t show_gen;
} DeliverJob;

static gboolean remap_after_search_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->remap_focus_id = 0;
    if (!ctx->running || ctx->remap_show_gen != ctx->show_generation) {
        ctx->restoring_focus = false;
        return G_SOURCE_REMOVE;
    }
    if (ctx->xid) {
        emocon_x11_map_no_focus(
            ctx->xid, ctx->always_on_top, true,
            ctx->has_pre_unmap_pos, ctx->pre_unmap_x, ctx->pre_unmap_y,
            ctx->panel_w, ctx->panel_h);
    } else if (ctx->win) {
        gtk_widget_set_visible(ctx->win, TRUE);
    }
    ctx->restoring_focus = false;
    return G_SOURCE_REMOVE;
}

static void schedule_remap_after_search(AppCtx *ctx, guint delay_ms) {
    if (!ctx) return;
    if (ctx->remap_focus_id) g_source_remove(ctx->remap_focus_id);
    ctx->remap_show_gen = ctx->show_generation;
    ctx->remap_focus_id = g_timeout_add(delay_ms, remap_after_search_cb, ctx);
}

typedef struct {
    AppCtx *ctx;
    int ticks;
} QuitAfterIbus;

static bool hide_window_to_bg(AppCtx *ctx);
static bool hide_window_to_bg_capturing_target(AppCtx *ctx, bool has_preset_token, uint64_t *io_token);
static void finish_close_after_deliver(AppCtx *ctx, bool direct_ok);

static void send_desktop_notification(const char *summary, const char *body) {
#ifdef __linux__
    if (getenv("EMOCON_SELFTEST") || emocon_delivery_disabled_for_test() || !summary || !*summary) return;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!bus) return;
    GVariantBuilder actions;
    g_variant_builder_init(&actions, G_VARIANT_TYPE("as"));
    GVariantBuilder hints;
    g_variant_builder_init(&hints, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&hints, "{sv}", "transient", g_variant_new_boolean(TRUE));
    const char *flatpak_id = getenv("FLATPAK_ID");
    const char *app_id = (flatpak_id && *flatpak_id) ? flatpak_id : "emocon";
    g_variant_builder_add(&hints, "{sv}", "desktop-entry", g_variant_new_string(app_id));
    g_dbus_connection_call(
        bus,
        "org.freedesktop.Notifications",
        "/org/freedesktop/Notifications",
        "org.freedesktop.Notifications",
        "Notify",
        g_variant_new("(susssasa{sv}i)", "Emocon", (guint32)0, app_id,
                      summary, body ? body : "", &actions, &hints, (gint32)2500),
        NULL, G_DBUS_CALL_FLAGS_NO_AUTO_START, 200, NULL, NULL, NULL);
    g_object_unref(bus);
#else
    (void)summary; (void)body;
#endif
}

static bool copy_text_fallback(AppCtx *ctx, const char *text) {
    if (!text || !*text || emocon_delivery_disabled_for_test()) return false;
    GdkDisplay *disp = gdk_display_get_default();
    GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
    bool copied = false;
    if (cb) {
        if (ctx) {
            emocon_arm_clip_suppress(ctx);
            emocon_gif_discard_pending_restore(ctx);
        }
        gdk_clipboard_set_text(cb, text);
        copied = true;
    }
#ifdef __APPLE__
    const char *copied_msg = "Copied. Press Cmd+V to paste.";
    const char *notify_body = "Press Cmd+V to paste.";
#else
    bool legacy_bridge = emocon_bridge_is_legacy();
    const char *copied_msg = legacy_bridge
        ? "Copied. Log out & back in once to activate updated GNOME bridge."
        : "Copied. Press Ctrl+V to paste.";
    const char *notify_body = legacy_bridge
        ? "Press Ctrl+V · log out & back in once to activate updated GNOME bridge."
        : "Press Ctrl+V to paste.";
#endif
    if (ctx && ctx->footer_label) {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label),
            copied ? copied_msg : "Direct typing unavailable (no clipboard)");
    }
    if (copied && (!ctx || !ctx->win || !gtk_widget_get_visible(ctx->win))) {
        send_desktop_notification("Emocon — Copied to clipboard", notify_body);
    }
    return copied;
}

static void on_ibus_commit_failed(const char *text, void *user_data) {
    AppCtx *ctx = (AppCtx *)user_data;
    if (!ctx || !text || !*text) return;
    if (!ctx->running) {
        /* Shutdown escalation: accumulate into combined shutdown buffer so earlier IBus text
         * and later DeliverJob text are copied together without overwriting each other. */
        if (ctx->shutdown_pending_text) {
            g_string_append(ctx->shutdown_pending_text, text);
        } else if (copy_text_fallback(ctx, text)) {
            ctx->shutdown_clip_escalated = true;
        }
        return;
    }
    ctx->ibus_fallback_triggered = true;
    copy_text_fallback(ctx, text);
    if (ctx->waiting_ibus_quit) {
        ctx->waiting_ibus_quit = false;
        finish_close_after_deliver(ctx, false);
    }
}

static gboolean quit_after_ibus_cb(gpointer data) {
    QuitAfterIbus *q = (QuitAfterIbus *)data;
    if (!q->ctx->running) {
        q->ctx->quit_ibus_id = 0;
        return G_SOURCE_REMOVE;
    }
    if (q->ctx->ibus_fallback_triggered) {
        q->ctx->waiting_ibus_quit = false;
        q->ctx->quit_ibus_id = 0;
        return G_SOURCE_REMOVE;
    }
    q->ticks++;
    /* Wait longer than IBus's 1500ms queue expiry (70 * 25ms = 1750ms) so in-flight commits
     * finish cleanly or escalate via on_ibus_commit_failed instead of getting truncated. */
    if (!emocon_ibus_has_pending() || q->ticks >= 70) {
        AppCtx *ctx = q->ctx;
        ctx->waiting_ibus_quit = false;
        q->ctx->quit_ibus_id = 0;
        emocon_quit(ctx);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static bool deliver_text_with_fallback_for_target(AppCtx *ctx, const char *text, uint64_t target_token) {
    if (!text || !*text) return true;
    /* Shared delivery layer ALWAYS refuses EMOCON_TARGET_INVALID before invoking any backend. */
    if (target_token == EMOCON_TARGET_INVALID) {
        copy_text_fallback(ctx, text);
        return false;
    }
    if (ctx) ctx->ibus_fallback_triggered = false;
    int rc = emocon_ibus_commit_for_target(text, target_token);
    if (rc == 1) return true;
    /* Target changed (-1) or backend unavailable (0) — never silently drop or fall through on mismatch! */
    copy_text_fallback(ctx, text);
    return false;
}

static gboolean clip_fallback_timeout_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->clip_fallback_timeout_id = 0;
    if (ctx->running && ctx->clip_fallback_hold && !ctx->keep_in_background
        && (!ctx->win || !gtk_widget_get_visible(ctx->win))) {
        ctx->clip_fallback_hold = false;
        emocon_quit(ctx);
    }
    return G_SOURCE_REMOVE;
}

static void quit_after_clipboard_store_cb(GObject *src, GAsyncResult *res, gpointer data) {
    g_autoptr(GCancellable) cancel = data;
    gboolean stored = gdk_clipboard_store_finish(GDK_CLIPBOARD(src), res, NULL);
    if (g_cancellable_is_cancelled(cancel)) return;
    AppCtx *ctx = g_object_get_data(G_OBJECT(cancel), "owner");
    if (!ctx || !ctx->running || ctx->keep_in_background) return;
    if (ctx->win && gtk_widget_get_visible(ctx->win)) return;
    if (stored) {
        emocon_quit(ctx);
    } else {
        /* No clipboard manager accepted ownership (e.g. minimal X11/Wayland); stay hidden briefly
         * with clipboard history paused until another app replaces the clipboard or 120s elapses. */
        ctx->clip_fallback_hold = true;
        if (ctx->clip_fallback_timeout_id) g_source_remove(ctx->clip_fallback_timeout_id);
        ctx->clip_fallback_timeout_id = g_timeout_add_seconds(120, clip_fallback_timeout_cb, ctx);
        hide_window_to_bg(ctx);
    }
}

static void finish_close_after_deliver(AppCtx *ctx, bool direct_ok) {
    if (!ctx || !ctx->running) return;
    if (ctx->keep_in_background) {
        hide_window_to_bg(ctx);
        return;
    }
    if (!direct_ok) {
        GdkDisplay *disp = gdk_display_get_default();
        GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
        if (cb) {
            if (!ctx->store_cancel) {
                ctx->store_cancel = g_cancellable_new();
                g_object_set_data(G_OBJECT(ctx->store_cancel), "owner", ctx);
            }
            gdk_clipboard_store_async(cb, G_PRIORITY_DEFAULT, ctx->store_cancel,
                                      quit_after_clipboard_store_cb, g_object_ref(ctx->store_cancel));
            return;
        }
    }
    if (emocon_ibus_has_pending()) {
        ctx->waiting_ibus_quit = true;
        QuitAfterIbus *q = g_new0(QuitAfterIbus, 1);
        q->ctx = ctx;
        g_clear_handle_id(&ctx->quit_ibus_id, g_source_remove);
        ctx->quit_ibus_id = g_timeout_add_full(G_PRIORITY_DEFAULT, 25, quit_after_ibus_cb, q, g_free);
    } else {
        emocon_quit(ctx);
    }
}

static void untrack_deliver_job(DeliverJob *job) {
    if (job && job->ctx && job->ctx->pending_deliver_jobs) {
        /* Preserve FIFO job order so shutdown fallback never scrambles queued picks. */
        g_ptr_array_remove(job->ctx->pending_deliver_jobs, job);
    }
}

static void schedule_deliver_job(
    AppCtx *ctx, const char *chars, bool should_close, guint delay_ms,
    uint64_t target_token, GSourceFunc cb)
{
    DeliverJob *job = g_new0(DeliverJob, 1);
    job->ctx = ctx;
    job->text = g_strdup(chars);
    job->should_close = should_close;
    job->target_token = target_token;
    job->show_gen = ctx->show_generation;
    if (!ctx->pending_deliver_jobs) {
        ctx->pending_deliver_jobs = g_ptr_array_new();
    }
    g_ptr_array_add(ctx->pending_deliver_jobs, job);
    job->source_id = g_timeout_add(delay_ms, cb, job);
}

static GString *take_pending_deliver_jobs_text(AppCtx *ctx) {
    GString *joined = g_string_new("");
    if (!ctx || !ctx->pending_deliver_jobs || ctx->pending_deliver_jobs->len == 0) return joined;
    for (guint i = 0; i < ctx->pending_deliver_jobs->len; i++) {
        DeliverJob *job = (DeliverJob *)g_ptr_array_index(ctx->pending_deliver_jobs, i);
        if (!job) continue;
        if (job->source_id) {
            g_source_remove(job->source_id);
            job->source_id = 0;
        }
        if (job->text && job->text[0]) {
            g_string_append(joined, job->text);
        }
        g_free(job->text);
        g_free(job);
    }
    g_ptr_array_set_size(ctx->pending_deliver_jobs, 0);
    return joined;
}

typedef struct {
    bool done;
    bool stored;
    bool abandoned;
} ShutdownClipStoreState;

static void on_shutdown_clip_store_done(GObject *src, GAsyncResult *res, gpointer data) {
    gboolean ok = gdk_clipboard_store_finish(GDK_CLIPBOARD(src), res, NULL);
    ShutdownClipStoreState *st = (ShutdownClipStoreState *)data;
    if (!st) return;
    st->stored = ok ? true : false;
    st->done = true;
    if (st->abandoned) {
        g_free(st);
    }
}

static void shutdown_flush_clipboard_if_escalated(AppCtx *ctx) {
    if (!ctx || !ctx->shutdown_clip_escalated || getenv("EMOCON_SELFTEST") || emocon_delivery_disabled_for_test()) return;
    GdkDisplay *disp = gdk_display_get_default();
    GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
    if (!cb) return;
    gdk_display_flush(disp);
    GCancellable *canc = g_cancellable_new();
    ShutdownClipStoreState *st = g_new0(ShutdownClipStoreState, 1);
    gdk_clipboard_store_async(cb, G_PRIORITY_DEFAULT, canc, on_shutdown_clip_store_done, st);
    gint64 deadline = g_get_monotonic_time() + (250 * G_TIME_SPAN_MILLISECOND);
    while (!st->done && g_get_monotonic_time() < deadline) {
        if (!g_main_context_iteration(NULL, FALSE)) {
            g_usleep(5000);
        }
    }
    bool stored_ok = (st->done && st->stored);
    if (!st->done) {
        st->abandoned = true;
        g_cancellable_cancel(canc);
        /* Let cancellation callback run if immediate */
        g_main_context_iteration(NULL, FALSE);
    } else {
        g_free(st);
    }
    g_object_unref(canc);
    if (!stored_ok) {
        fprintf(stderr, "emocon: warning: clipboard manager did not confirm persistence for undelivered text on exit\n");
        send_desktop_notification(
            "Emocon clipboard notice",
            "Undelivered text could not be confirmed with a clipboard manager before exit.");
    }
}

static gboolean commit_after_unmap_cb(gpointer data) {
    DeliverJob *job = (DeliverJob *)data;
    job->source_id = 0;
    untrack_deliver_job(job);
    AppCtx *ctx = job->ctx;
    bool should_close = job->should_close;
    uint64_t job_show_gen = job->show_gen;
    bool direct_ok = true;
    if (ctx && ctx->running) {
        if (job_show_gen != ctx->show_generation) {
            copy_text_fallback(ctx, job->text);
            direct_ok = false;
        } else {
            direct_ok = deliver_text_with_fallback_for_target(ctx, job->text, job->target_token);
        }
    }
    g_free(job->text);
    g_free(job);
    if (!ctx || !ctx->running) return G_SOURCE_REMOVE;
    if (should_close) {
        ctx->restoring_focus = false;
        finish_close_after_deliver(ctx, direct_ok);
        return G_SOURCE_REMOVE;
    }
    if (job_show_gen == ctx->show_generation) {
        schedule_remap_after_search(ctx, 85);
    } else {
        ctx->restoring_focus = false;
    }
    return G_SOURCE_REMOVE;
}

static gboolean commit_after_bridge_focus_cb(gpointer data) {
    DeliverJob *job = (DeliverJob *)data;
    job->source_id = 0;
    untrack_deliver_job(job);
    AppCtx *ctx = job->ctx;
    bool should_quit = job->should_close;
    bool direct_ok = true;
    if (ctx && ctx->running) {
        if (job->show_gen != ctx->show_generation) {
            copy_text_fallback(ctx, job->text);
            direct_ok = false;
        } else {
            direct_ok = deliver_text_with_fallback_for_target(ctx, job->text, job->target_token);
        }
    }
    g_free(job->text);
    g_free(job);
    if (ctx && ctx->running && should_quit) {
        finish_close_after_deliver(ctx, direct_ok);
    }
    return G_SOURCE_REMOVE;
}

bool emocon_skip_delivery_for_test(AppCtx *ctx, bool should_close) {
    if (getenv("EMOCON_SELFTEST")) return true;
    if (!emocon_delivery_disabled_for_test()) return false;
    /* Exercise the normal hide/reset path without touching the target or clipboard. */
    if (should_close) emocon_hide_or_quit(ctx);
    return true;
}

void emocon_deliver_text_for_target(
    AppCtx *ctx, const char *chars, bool should_close, bool has_preset_token, uint64_t preset_token)
{
    if (!ctx || !chars || !*chars || emocon_skip_delivery_for_test(ctx, should_close)) return;
    if (should_close) {
        /* Capture the immutable target identity BEFORE hiding the picker so a disappeared
         * target or focus switch during the 45-75ms handoff delay never redirects private text. */
        if (ctx->keep_in_background) {
            uint64_t tok = preset_token;
            bool focused = hide_window_to_bg_capturing_target(ctx, has_preset_token, &tok);
            if (tok == EMOCON_TARGET_INVALID) {
                copy_text_fallback(ctx, chars);
                return;
            }
            schedule_deliver_job(ctx, chars, false, focused ? 45 : 75, tok, commit_after_bridge_focus_cb);
            return;
        }
        uint64_t tok = has_preset_token ? preset_token : emocon_bridge_peek_target();
        ctx->search_active = false;
        ctx->esc_cleared_search = false;
        gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
        gtk_widget_set_visible(ctx->win, FALSE);
        if (tok == EMOCON_TARGET_INVALID) {
            copy_text_fallback(ctx, chars);
            finish_close_after_deliver(ctx, false);
            return;
        }
        bool focused = (tok != 0) ? emocon_bridge_focus_last() : false;
        schedule_deliver_job(ctx, chars, true, focused ? 45 : 75, tok, commit_after_bridge_focus_cb);
        return;
    }
    if (ctx->search_active || gtk_window_is_active(GTK_WINDOW(ctx->win))) {
        uint64_t tok = has_preset_token ? preset_token : emocon_bridge_peek_target();
        ctx->search_active = false;
        ctx->esc_cleared_search = false;
        gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
        if (tok == EMOCON_TARGET_INVALID) {
            copy_text_fallback(ctx, chars);
            return;
        }
        if (tok != 0) {
            /* Focus the captured target AFTER dropping Emocon's X11 input hint so XWayland
             * focus handoff never races with WM_HINTS.input=true; wait ~45ms for IM focus. */
            emocon_bridge_focus_last();
            schedule_deliver_job(ctx, chars, false, 45, tok, commit_after_bridge_focus_cb);
            return;
        }
        if (ctx->xid && !ctx->restoring_focus) {
            ctx->restoring_focus = true;
            ctx->has_pre_unmap_pos = emocon_x11_get_window_pos(ctx->xid, &ctx->pre_unmap_x, &ctx->pre_unmap_y);
            gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
            emocon_x11_withdraw_window(ctx->xid);
            schedule_deliver_job(ctx, chars, false, 75, 0, commit_after_unmap_cb);
            return;
        }
        /* Opt-in pure Wayland wlroots multi-pick (EMOCON_WAYLAND_VK_DIRECT=1, no XID): briefly
         * hide to return keyboard focus before typing, then remap via remap_after_search_cb. */
        if (!ctx->xid && !ctx->restoring_focus && emocon_bridge_wayland_vk_direct_active()) {
            ctx->restoring_focus = true;
            gtk_widget_set_visible(ctx->win, FALSE);
            schedule_deliver_job(ctx, chars, false, 75, 0, commit_after_unmap_cb);
            return;
        }
    }
    uint64_t tok = has_preset_token ? preset_token : emocon_bridge_capture_target();
    /* Never dispatch synthetic virtual-keyboard text while Emocon itself is still active! */
    if (tok == 0 && ctx->win && gtk_window_is_active(GTK_WINDOW(ctx->win)) && emocon_bridge_wayland_vk_direct_active()) {
        copy_text_fallback(ctx, chars);
        return;
    }
    deliver_text_with_fallback_for_target(ctx, chars, tok);
}

void emocon_deliver_text(AppCtx *ctx, const char *chars, bool should_close) {
    emocon_deliver_text_for_target(ctx, chars, should_close, false, 0);
}

/* ---- Grid cells & section builder ---- */

typedef struct {
    AppCtx *ctx;
    const char *kind;
    const char *val_id;
    const char *chars;
    const char *hover;
    char buf[]; /* Single contiguous allocation for all 4 strings */
} CellData;

static CellData *cell_data_new(AppCtx *ctx, const char *kind, const char *val_id, const char *chars, const char *hover) {
    size_t l1 = strlen(kind) + 1, l2 = strlen(val_id) + 1, l3 = strlen(chars) + 1, l4 = strlen(hover) + 1;
    CellData *d = (CellData *)g_malloc(sizeof(CellData) + l1 + l2 + l3 + l4);
    d->ctx = ctx;
    char *p = d->buf;
    d->kind = p;   memcpy(p, kind, l1);   p += l1;
    d->val_id = p; memcpy(p, val_id, l2); p += l2;
    d->chars = p;  memcpy(p, chars, l3);  p += l3;
    d->hover = p;  memcpy(p, hover, l4);
    return d;
}

static void cell_data_free(gpointer p, GClosure *c) {
    (void)c;
    g_free(p);
}

void emocon_attach_cell_data(AppCtx *ctx, GtkWidget *w, const char *kind, const char *val_id, const char *chars, const char *hover) {
    if (!ctx || !w) return;
    CellData *cd = cell_data_new(ctx, kind ? kind : "", val_id ? val_id : "", chars ? chars : "", hover ? hover : "");
    g_object_set_data_full(G_OBJECT(w), "cell_data", cd, g_free);
}

static CellData *find_cell_data_at(GtkWidget *container, double x, double y) {
    GtkWidget *w = gtk_widget_pick(container, x, y, GTK_PICK_DEFAULT);
    while (w && w != container) {
        CellData *d = (CellData *)g_object_get_data(G_OBJECT(w), "cell_data");
        if (d) return d;
        w = gtk_widget_get_parent(w);
    }
    return NULL;
}

static gboolean clear_cell_flash_cb(gpointer data) {
    GtkWidget *w = GTK_WIDGET(data);
    gtk_widget_remove_css_class(w, "emocon-cell-flash");
    g_object_unref(w);
    return G_SOURCE_REMOVE;
}

void emocon_update_pause_ui(AppCtx *ctx) {
    GtkWidget *btn = ctx->clip_pause_btn;
    if (!btn) return;
    const char *label = "Pause";
    const char *tip = "Pause clipboard capture for 10 minutes";
    char timed[32];
    if (ctx->clip_paused) {
        gtk_widget_add_css_class(btn, "paused");
        label = "Paused";
        tip = "Resume clipboard capture";
        if (ctx->clip_pause_until_us > 0) {
            gint64 left = MAX((gint64)1, ctx->clip_pause_until_us - g_get_monotonic_time());
            snprintf(timed, sizeof(timed), "Paused %dm", (int)((left - 1) / (60 * G_USEC_PER_SEC)) + 1);
            label = timed;
            tip = "Keep clipboard capture paused indefinitely";
        }
    } else {
        gtk_widget_remove_css_class(btn, "paused");
    }
    gtk_button_set_label(GTK_BUTTON(btn), label);
    gtk_widget_set_tooltip_text(btn, tip);
}

static bool capture_paused(AppCtx *ctx) {
    if (ctx->clip_paused && ctx->clip_pause_until_us > 0
        && g_get_monotonic_time() >= ctx->clip_pause_until_us) {
        ctx->clip_paused = false;
        ctx->clip_pause_until_us = 0;
        g_clear_handle_id(&ctx->clip_pause_tick_id, g_source_remove);
        emocon_update_pause_ui(ctx);
    }
    return ctx->clip_paused;
}

static gboolean pause_tick(gpointer data) {
    AppCtx *ctx = data;
    if (!capture_paused(ctx)) return G_SOURCE_REMOVE;
    emocon_update_pause_ui(ctx);
    return G_SOURCE_CONTINUE;
}

void emocon_toggle_clip_pause(AppCtx *ctx) {
    if (!capture_paused(ctx)) {
        emocon_cancel_clip_reads(ctx);
        ctx->clip_paused = true;
        ctx->clip_pause_until_us = g_get_monotonic_time() + 600 * G_USEC_PER_SEC;
        ctx->clip_pause_tick_id = g_timeout_add_seconds(15, pause_tick, ctx);
    } else if (ctx->clip_pause_until_us > 0) {
        ctx->clip_pause_until_us = 0;
        g_clear_handle_id(&ctx->clip_pause_tick_id, g_source_remove);
    } else {
        ctx->clip_paused = false;
    }
    emocon_update_pause_ui(ctx);
}

void emocon_cancel_clip_reads(AppCtx *ctx) {
    if (ctx->clip_read_cancel) {
        g_cancellable_cancel(ctx->clip_read_cancel);
        g_clear_object(&ctx->clip_read_cancel);
    }
}

/* GTK can report empty formats followed by several offers for one selection.
 * Local writes and delayed restores must not spend the external one-shot. */
bool emocon_skip_clipboard_change(AppCtx *ctx, bool local, bool has_formats, gint64 now) {
    if (local && ctx->suppress_next_clip) return true;
    if (!has_formats) return true;
    if (ctx->skip_next_clip_until_us > 0 && now <= ctx->skip_next_clip_until_us) {
        ctx->skip_next_clip_until_us = 0;
        ctx->private_burst_until_us = now + 500 * G_TIME_SPAN_MILLISECOND;
        return true;
    }
    ctx->skip_next_clip_until_us = 0;
    if (now < ctx->private_burst_until_us) return true;
    ctx->private_burst_until_us = 0;
    return capture_paused(ctx);
}

static bool skip_capture(AppCtx *ctx) {
    gint64 now = g_get_monotonic_time();
    return capture_paused(ctx) || now <= ctx->skip_next_clip_until_us || now < ctx->private_burst_until_us;
}

/* Each read holds its own cancellation token through finish(), even when GTK
 * queued a successful result immediately before cancellation or host close. */
static AppCtx *clip_read_owner(GCancellable *cancel) {
    return g_cancellable_is_cancelled(cancel) ? NULL : g_object_get_data(G_OBJECT(cancel), "owner");
}

static void on_clipboard_text_ready(GObject *src, GAsyncResult *res, gpointer data) {
    g_autoptr(GCancellable) cancel = data;
    AppCtx *ctx = clip_read_owner(cancel);
    GError *err = NULL;
    char *text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(src), res, &err);
    if (err) {
        g_error_free(err);
        g_free(text);
        return;
    }
    if (!text || !*text || !ctx || !ctx->running || ctx->config_read_only || ctx->clip_index_damaged || !ctx->clipboard_enabled
        || skip_capture(ctx)) {
        g_free(text);
        return;
    }
    char *dir = (ctx->clip_dir && ctx->clip_dir[0])
        ? g_strdup(ctx->clip_dir)
        : host_storage_subdir("XDG_CACHE_HOME", "LOCALAPPDATA", ".cache", NULL, "clip");
    g_mkdir_with_parents(dir, 0700);
    ctx->clip_seq++;
    char fname[64];
    snprintf(fname, sizeof(fname), ".incoming-%lu-%lu.tmp", host_current_pid(), (unsigned long)ctx->clip_seq);
    char *tmp_path = g_build_filename(dir, fname, NULL);
    if (g_file_set_contents(tmp_path, text, -1, NULL)) {
        char *ep = emocon_escape_tsv(tmp_path);
        emocon_queue_cmdf(ctx, "CLIP_INGEST\t%s", ep);
        g_free(ep);
        if (strcmp(ctx->page, "snippets") == 0 && !ctx->in_settings && !ctx->in_shortcuts) {
            emocon_request_view(ctx, true);
        }
    }
    g_free(tmp_path);
    g_free(dir);
    g_free(text);
}

void emocon_save_clipboard_texture(AppCtx *ctx, GdkTexture *tex) {
    if (!tex || !ctx || !ctx->running || ctx->config_read_only || ctx->clip_index_damaged || !ctx->clipboard_enabled
        || skip_capture(ctx)) return;
    int w = gdk_texture_get_width(tex);
    int h = gdk_texture_get_height(tex);
    char *dir = (ctx->clip_dir && ctx->clip_dir[0])
        ? g_strdup(ctx->clip_dir)
        : host_storage_subdir("XDG_CACHE_HOME", "LOCALAPPDATA", ".cache", NULL, "clip");
    g_mkdir_with_parents(dir, 0700);
    ctx->clip_seq++;
    char fname[64];
    snprintf(fname, sizeof(fname), ".incoming-%lu-%lu.png", host_current_pid(), (unsigned long)ctx->clip_seq);
    char *tmp_path = g_build_filename(dir, fname, NULL);
    if (gdk_texture_save_to_png(tex, tmp_path)) {
        char *ep = emocon_escape_tsv(tmp_path);
        emocon_queue_cmdf(ctx, "CLIP_INGEST_IMG\t%s\t%d\t%d", ep, w, h);
        g_free(ep);
        if (strcmp(ctx->page, "snippets") == 0 && !ctx->in_settings && !ctx->in_shortcuts) {
            emocon_request_view(ctx, true);
        }
    }
    g_free(tmp_path);
    g_free(dir);
}

static void on_clipboard_texture_ready(GObject *src, GAsyncResult *res, gpointer data) {
    g_autoptr(GCancellable) cancel = data;
    AppCtx *ctx = clip_read_owner(cancel);
    GError *err = NULL;
    GdkTexture *tex = gdk_clipboard_read_texture_finish(GDK_CLIPBOARD(src), res, &err);
    if (err) {
        g_error_free(err);
        if (tex) g_object_unref(tex);
        return;
    }
    if (tex) {
        emocon_save_clipboard_texture(ctx, tex);
        g_object_unref(tex);
    }
}

typedef struct {
    AppCtx *ctx;
    GCancellable *cancel;
    char *tmp_path;
} ClipGifCopyJob;

static void on_clipboard_gif_copied(bool ok, bool oversize, gsize written, gpointer data) {
    ClipGifCopyJob *job = (ClipGifCopyJob *)data;
    bool alive = !(job->cancel && g_cancellable_is_cancelled(job->cancel))
        && job->ctx && job->ctx->running && !job->ctx->config_read_only && !job->ctx->clip_index_damaged && !job->ctx->gif_index_damaged && job->ctx->clipboard_enabled
        && !skip_capture(job->ctx);
    if (alive && ok && written > 14) {
        char *ep = emocon_escape_tsv(job->tmp_path);
        emocon_queue_cmdf(job->ctx, "GIF_IMPORT\t%s\t\tClipboard\tclipboard\t\t1", ep);
        g_free(ep);
        if (strcmp(job->ctx->page, "gifs") == 0 && !job->ctx->in_settings && !job->ctx->in_shortcuts) {
            emocon_request_chips(job->ctx, "gifs");
            if (strcmp(job->ctx->active_cat, "Online") != 0) {
                emocon_request_view(job->ctx, true);
            }
        }
    } else {
        if (alive && oversize && job->ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(job->ctx->footer_label), "Copied GIF skipped (>25 MB limit)");
        }
        g_unlink(job->tmp_path);
    }
    if (job->cancel) g_object_unref(job->cancel);
    g_free(job->tmp_path);
    g_free(job);
}

static void on_clipboard_gif_ready(GObject *src, GAsyncResult *res, gpointer data) {
    g_autoptr(GCancellable) cancel = data;
    AppCtx *ctx = clip_read_owner(cancel);
    GError *err = NULL;
    const char *out_mime = NULL;
    GInputStream *is = gdk_clipboard_read_finish(GDK_CLIPBOARD(src), res, &out_mime, &err);
    if (err) {
        g_error_free(err);
        if (is) g_object_unref(is);
        return;
    }
    if (!is || !ctx || !ctx->running || ctx->config_read_only || ctx->clip_index_damaged || ctx->gif_index_damaged || !ctx->clipboard_enabled
        || skip_capture(ctx)) {
        if (is) g_object_unref(is);
        return;
    }
    char *dir = (ctx->gif_dir && ctx->gif_dir[0])
        ? g_strdup(ctx->gif_dir)
        : host_storage_subdir("XDG_DATA_HOME", "LOCALAPPDATA", ".local", "share", "gifs");
    g_mkdir_with_parents(dir, 0700);
    ctx->clip_seq++;
    char fname[64];
    snprintf(fname, sizeof(fname), ".incoming-%lu-%lu.gif", host_current_pid(), (unsigned long)ctx->clip_seq);
    char *tmp_path = g_build_filename(dir, fname, NULL);
    g_free(dir);

    ClipGifCopyJob *job = g_new0(ClipGifCopyJob, 1);
    job->ctx = ctx;
    job->cancel = g_object_ref(cancel);
    job->tmp_path = tmp_path;
    emocon_stream_copy_bounded_async(
        is, tmp_path, 25U * 1024U * 1024U,
        job->cancel, on_clipboard_gif_copied, job);
    g_object_unref(is);
}

#define EMOCON_MAX_CLIP_HTML_BYTES (65536U)

typedef struct {
    AppCtx *ctx;
    GCancellable *cancel;
    GInputStream *html_stream;
    GByteArray *html_buf;
    GdkTexture *tex;
    bool html_done;
    bool tex_done;
} ClipHtmlCaptureJob;

static void clip_html_job_free(ClipHtmlCaptureJob *j) {
    if (!j) return;
    if (j->html_stream) {
        g_input_stream_close(j->html_stream, NULL, NULL);
        g_object_unref(j->html_stream);
    }
    if (j->html_buf) g_byte_array_unref(j->html_buf);
    if (j->tex) g_object_unref(j->tex);
    if (j->cancel) g_object_unref(j->cancel);
    g_free(j);
}

uint64_t emocon_stash_clip_fallback(AppCtx *ctx, GdkTexture *tex) {
    if (!ctx || !tex) return 0;
    if (!ctx->clip_html_fallbacks) {
        ctx->clip_html_fallbacks = g_hash_table_new_full(
            g_direct_hash, g_direct_equal, NULL, g_object_unref);
    }
    if (g_hash_table_size(ctx->clip_html_fallbacks) >= 16) {
        g_hash_table_remove_all(ctx->clip_html_fallbacks);
    }
    ctx->clip_html_seq++;
    if (ctx->clip_html_seq == 0) ctx->clip_html_seq = 1;
    uint64_t seq = ctx->clip_html_seq;
    g_hash_table_replace(
        ctx->clip_html_fallbacks,
        GSIZE_TO_POINTER((gsize)seq),
        g_object_ref(tex));
    return seq;
}

static void clip_html_job_maybe_finish(ClipHtmlCaptureJob *job) {
    if (!job || !job->html_done || !job->tex_done) return;
    bool alive = !(job->cancel && g_cancellable_is_cancelled(job->cancel))
        && job->ctx && job->ctx->running && !job->ctx->config_read_only && !job->ctx->clip_index_damaged && job->ctx->clipboard_enabled
        && !skip_capture(job->ctx);
    if (!alive) {
        clip_html_job_free(job);
        return;
    }
    bool queued_html = false;
    if (job->html_buf && job->html_buf->len > 0 && job->html_buf->len <= EMOCON_MAX_CLIP_HTML_BYTES) {
        const char *ptr = (const char *)job->html_buf->data;
        gsize len = job->html_buf->len;
        if (g_utf8_validate(ptr, (gssize)len, NULL)) {
            uint64_t seq = job->tex ? emocon_stash_clip_fallback(job->ctx, job->tex) : 0;
            char *html = g_strndup(ptr, len);
            char *eh = emocon_escape_tsv(html);
            emocon_queue_cmdf(job->ctx, "CLIP_CHECK_HTML_GIF\t%lu\t%s", (unsigned long)seq, eh);
            g_free(eh);
            g_free(html);
            queued_html = true;
        }
    }
    if (!queued_html && job->tex) {
        emocon_save_clipboard_texture(job->ctx, job->tex);
    }
    clip_html_job_free(job);
}

static void on_clipboard_html_chunk_ready(GObject *src, GAsyncResult *res, gpointer data);

static void clip_html_read_next_chunk(ClipHtmlCaptureJob *job) {
    gsize rem = EMOCON_MAX_CLIP_HTML_BYTES - job->html_buf->len;
    if (!job->html_stream || rem == 0) {
        if (job->html_stream) {
            g_input_stream_close(job->html_stream, NULL, NULL);
            g_clear_object(&job->html_stream);
        }
        job->html_done = true;
        clip_html_job_maybe_finish(job);
        return;
    }
    gsize want = rem < 8192U ? rem : 8192U;
    g_input_stream_read_bytes_async(
        job->html_stream, want, G_PRIORITY_DEFAULT, job->cancel,
        on_clipboard_html_chunk_ready, job);
}

static void on_clipboard_html_chunk_ready(GObject *src, GAsyncResult *res, gpointer data) {
    ClipHtmlCaptureJob *job = (ClipHtmlCaptureJob *)data;
    GError *err = NULL;
    GBytes *gb = g_input_stream_read_bytes_finish(G_INPUT_STREAM(src), res, &err);
    if (err || !gb) {
        if (err) g_error_free(err);
        if (gb) g_bytes_unref(gb);
        if (job->html_stream) {
            g_input_stream_close(job->html_stream, NULL, NULL);
            g_clear_object(&job->html_stream);
        }
        job->html_done = true;
        clip_html_job_maybe_finish(job);
        return;
    }
    gsize n = 0;
    const uint8_t *bytes = (const uint8_t *)g_bytes_get_data(gb, &n);
    if (n == 0) {
        g_bytes_unref(gb);
        if (job->html_stream) {
            g_input_stream_close(job->html_stream, NULL, NULL);
            g_clear_object(&job->html_stream);
        }
        job->html_done = true;
        clip_html_job_maybe_finish(job);
        return;
    }
    if (bytes && job->html_buf->len + n <= EMOCON_MAX_CLIP_HTML_BYTES) {
        g_byte_array_append(job->html_buf, bytes, (guint)n);
    }
    g_bytes_unref(gb);
    clip_html_read_next_chunk(job);
}

static void on_clipboard_html_stream_ready(GObject *src, GAsyncResult *res, gpointer data) {
    ClipHtmlCaptureJob *job = (ClipHtmlCaptureJob *)data;
    GError *err = NULL;
    const char *out_mime = NULL;
    GInputStream *is = gdk_clipboard_read_finish(GDK_CLIPBOARD(src), res, &out_mime, &err);
    if (err || !is) {
        if (err) g_error_free(err);
        if (is) g_object_unref(is);
        job->html_done = true;
        clip_html_job_maybe_finish(job);
        return;
    }
    job->html_stream = is; /* takes ownership */
    clip_html_read_next_chunk(job);
}

static void on_clipboard_html_tex_ready(GObject *src, GAsyncResult *res, gpointer data) {
    ClipHtmlCaptureJob *job = (ClipHtmlCaptureJob *)data;
    GError *err = NULL;
    GdkTexture *tex = gdk_clipboard_read_texture_finish(GDK_CLIPBOARD(src), res, &err);
    if (err) {
        g_error_free(err);
        if (tex) g_object_unref(tex);
        tex = NULL;
    }
    job->tex = tex; /* takes ownership */
    job->tex_done = true;
    clip_html_job_maybe_finish(job);
}

static GdkTexture *take_clip_html_fallback(AppCtx *ctx, const char *seq_str) {
    if (!ctx || !ctx->clip_html_fallbacks || !seq_str || !*seq_str) return NULL;
    unsigned long seq = strtoul(seq_str, NULL, 10);
    if (seq == 0) return NULL;
    gpointer key = GSIZE_TO_POINTER((gsize)seq);
    GdkTexture *tex = (GdkTexture *)g_hash_table_lookup(ctx->clip_html_fallbacks, key);
    if (tex) {
        g_object_ref(tex);
        g_hash_table_remove(ctx->clip_html_fallbacks, key);
    }
    return tex;
}

static void on_clipboard_changed(GdkClipboard *cb, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->running) return;
    if (ctx->clip_fallback_hold) {
        /* While temporarily holding fallback clipboard text with keep_in_background=false,
         * never ingest clipboard history; exit as soon as another app takes ownership. */
        if (!gdk_clipboard_is_local(cb) && !ctx->keep_in_background
            && (!ctx->win || !gtk_widget_get_visible(ctx->win))) {
            ctx->clip_fallback_hold = false;
            emocon_quit(ctx);
        }
        return;
    }
    bool local = gdk_clipboard_is_local(cb);
    GdkContentFormats *fmts = gdk_clipboard_get_formats(cb);
    gsize types = 0, mimes_count = 0;
    if (fmts) {
        gdk_content_formats_get_gtypes(fmts, &types);
        gdk_content_formats_get_mime_types(fmts, &mimes_count);
    }
    bool skip = emocon_skip_clipboard_change(ctx, local, types || mimes_count, g_get_monotonic_time());
    if (local && ctx->suppress_next_clip) return;
    emocon_cancel_clip_reads(ctx);
    emocon_gif_cancel_pending_restore(ctx);
    if (skip || !ctx->running || ctx->config_read_only || ctx->clip_index_damaged || !ctx->clipboard_enabled) return;
    GCancellable *cancel = ctx->clip_read_cancel = g_cancellable_new();
    g_object_set_data(G_OBJECT(cancel), "owner", ctx);
    if (fmts) {
        if (gdk_content_formats_contain_mime_type(fmts, "x-kde-passwordManagerHint")
            || gdk_content_formats_contain_mime_type(fmts, "application/x-nspasteboard-concealed")) {
            return;
        }
        /* Capture animated GIFs natively into the Local GIF Vault without flattening to static PNG */
        if (!ctx->gif_index_damaged && gdk_content_formats_contain_mime_type(fmts, "image/gif")) {
            const char *mimes[2] = { "image/gif", NULL };
            gdk_clipboard_read_async(cb, mimes, G_PRIORITY_DEFAULT, cancel, on_clipboard_gif_ready, g_object_ref(cancel));
            return;
        }
        bool has_img = gdk_content_formats_contain_gtype(fmts, GDK_TYPE_TEXTURE)
            || gdk_content_formats_contain_mime_type(fmts, "image/png")
            || gdk_content_formats_contain_mime_type(fmts, "image/jpeg");
        if (has_img) {
            /* Browsers (Chrome/Firefox) put <img src="...gif"> in text/html on "Copy Image" while
             * flattening image/png to frame 1 — inspect text/html first to grab the real animated GIF! */
            if (gdk_content_formats_contain_mime_type(fmts, "text/html")) {
                ClipHtmlCaptureJob *job = g_new0(ClipHtmlCaptureJob, 1);
                job->ctx = ctx;
                job->cancel = g_object_ref(cancel);
                job->html_buf = g_byte_array_sized_new(1024);
                const char *hmimes[2] = { "text/html", NULL };
                gdk_clipboard_read_async(cb, hmimes, G_PRIORITY_DEFAULT, job->cancel, on_clipboard_html_stream_ready, job);
                gdk_clipboard_read_texture_async(cb, job->cancel, on_clipboard_html_tex_ready, job);
                return;
            }
            gdk_clipboard_read_texture_async(cb, cancel, on_clipboard_texture_ready, g_object_ref(cancel));
            return;
        }
    }
    gdk_clipboard_read_text_async(cb, cancel, on_clipboard_text_ready, g_object_ref(cancel));
}

static gboolean clear_clip_suppress_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (ctx) {
        ctx->suppress_next_clip = false;
        ctx->clip_suppress_id = 0;
    }
    return G_SOURCE_REMOVE;
}

void emocon_arm_clip_suppress(AppCtx *ctx) {
    if (!ctx) return;
    ctx->suppress_next_clip = true;
    if (ctx->clip_suppress_id) {
        g_source_remove(ctx->clip_suppress_id);
        ctx->clip_suppress_id = 0;
    }
    ctx->clip_suppress_id = g_timeout_add(500, clear_clip_suppress_cb, ctx);
}

static gboolean delayed_hide_or_quit_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->post_paste_close_id = 0;
    if (ctx->running) {
        emocon_hide_or_quit(ctx);
    }
    return G_SOURCE_REMOVE;
}

static void schedule_post_paste_close(AppCtx *ctx) {
    if (!ctx || !ctx->running) return;
    /* Let target app finish reading our clipboard selection before hiding or exiting */
    guint delay_ms = ctx->keep_in_background ? 250 : 450;
    if (ctx->post_paste_close_id) {
        g_source_remove(ctx->post_paste_close_id);
        ctx->post_paste_close_id = 0;
    }
    ctx->post_paste_close_id = g_timeout_add(delay_ms, delayed_hide_or_quit_cb, ctx);
}

bool emocon_finish_clipboard_paste_delivery_for_target(
    AppCtx *ctx, bool had_focus, bool should_close, bool has_preset_token, uint64_t target_token,
    const char *pasted_msg, const char *copied_msg)
{
    uint64_t tok = has_preset_token ? target_token : emocon_bridge_capture_target();
    if (tok == 0 && emocon_bridge_wayland_vk_direct_active()) {
        /* Opt-in non-GNOME wlroots Wayland (EMOCON_WAYLAND_VK_DIRECT=1): drop Emocon focus first,
         * wait briefly for compositor focus return, verify Emocon is NOT active, then dispatch Ctrl+V. */
        uint64_t start_gen = ctx->show_generation;
        bool hid_window = false;
        ctx->search_active = false;
        ctx->esc_cleared_search = false;
        if (ctx->win) gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
        if (should_close || !ctx->xid) {
            if (ctx->win) {
                gtk_widget_set_visible(ctx->win, FALSE);
                hid_window = true;
            }
        } else if (!ctx->restoring_focus) {
            ctx->restoring_focus = true;
            ctx->has_pre_unmap_pos = emocon_x11_get_window_pos(ctx->xid, &ctx->pre_unmap_x, &ctx->pre_unmap_y);
            emocon_x11_withdraw_window(ctx->xid);
            hid_window = true;
        }
        GdkDisplay *disp = gdk_display_get_default();
        if (disp) gdk_display_flush(disp);
        gint64 deadline = g_get_monotonic_time() + (45 * 1000);
        while (ctx->running && ctx->show_generation == start_gen && g_get_monotonic_time() < deadline) {
            g_main_context_iteration(NULL, FALSE);
            g_usleep(5000);
        }
        bool pasted = false;
        if (ctx->running && ctx->show_generation == start_gen
            && (!ctx->win || !gtk_window_is_active(GTK_WINDOW(ctx->win)))) {
            pasted = emocon_bridge_paste_clipboard_for_target(0);
        }
        if (!should_close && hid_window && ctx->running && ctx->show_generation == start_gen) {
            schedule_remap_after_search(ctx, 95);
        }
        if (pasted) {
            if (ctx->footer_label && pasted_msg) gtk_label_set_text(GTK_LABEL(ctx->footer_label), pasted_msg);
            if (should_close) schedule_post_paste_close(ctx);
            return true;
        }
        /* If close-on-pick hid the pure-Wayland window with background mode disabled and paste
         * failed, remap the window so the user sees the copied fallback (never leave stranded hidden!). */
        if (should_close && hid_window && !ctx->keep_in_background && ctx->running && ctx->win) {
            gtk_widget_set_visible(ctx->win, TRUE);
        }
        /* Paste failed or was superseded: fall through to manual Ctrl+V clipboard fallback! */
    } else if (tok != EMOCON_TARGET_INVALID && emocon_bridge_paste_clipboard_for_target(tok)) {
        if (ctx->footer_label) gtk_label_set_text(GTK_LABEL(ctx->footer_label), pasted_msg);
        if (should_close) schedule_post_paste_close(ctx);
        return true;
    }
    const char *fb_msg = emocon_bridge_is_legacy()
        ? "Copied. Log out & back in once to activate updated GNOME bridge."
        : (copied_msg ? copied_msg : "Your selection is on the clipboard. Paste it with " EMOCON_PASTE_KEY ".");
    if (ctx->footer_label) {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), fb_msg);
    }
    if (should_close && ctx->keep_in_background) {
        send_desktop_notification("Emocon — Copied to clipboard", fb_msg);
        emocon_hide_or_quit(ctx);
        return false;
    }
    /* On X11 without the GNOME Wayland bridge, briefly withdraw Emocon so the WM
     * returns keyboard focus to the underlying target app, then remap with input=false. */
    if (had_focus && ctx->xid && !ctx->restoring_focus) {
        ctx->restoring_focus = true;
        ctx->has_pre_unmap_pos = emocon_x11_get_window_pos(ctx->xid, &ctx->pre_unmap_x, &ctx->pre_unmap_y);
        gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
        emocon_x11_withdraw_window(ctx->xid);
        schedule_remap_after_search(ctx, 90);
    }
    return false;
}

bool emocon_finish_clipboard_paste_delivery(
    AppCtx *ctx, bool had_focus, bool should_close,
    const char *pasted_msg, const char *copied_msg)
{
    return emocon_finish_clipboard_paste_delivery_for_target(
        ctx, had_focus, should_close, false, 0, pasted_msg, copied_msg);
}

static void deliver_clip_image(AppCtx *ctx, const char *path, bool should_close) {
    if (!ctx || !path || !*path || emocon_skip_delivery_for_test(ctx, should_close)) return;
    GError *err = NULL;
    GdkTexture *tex = gdk_texture_new_from_filename(path, &err);
    if (err) g_error_free(err);
    if (!tex) return;
    GdkDisplay *disp = gdk_display_get_default();
    GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
    if (cb) {
        emocon_gif_discard_pending_restore(ctx);
        emocon_arm_clip_suppress(ctx);
        gdk_clipboard_set_texture(cb, tex);
        if (disp) gdk_display_flush(disp);
    }
    g_object_unref(tex);

    bool had_focus = (ctx->search_active || gtk_window_is_active(GTK_WINDOW(ctx->win)));
    if (had_focus) {
        ctx->search_active = false;
        ctx->esc_cleared_search = false;
        gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
    }

    emocon_finish_clipboard_paste_delivery(
        ctx, had_focus, should_close,
        "Image pasted ✓",
        "Image copied · press " EMOCON_PASTE_KEY " to paste");
}

bool emocon_text_needs_clipboard_paste(const char *text, size_t len) {
    if (!text || len == 0) return false;
    if (len > 2048) return true;
    return memchr(text, '\n', len) != NULL
        || memchr(text, '\r', len) != NULL
        || memchr(text, '\t', len) != NULL;
}

static void deliver_text_payload(AppCtx *ctx, const char *payload) {
    if (!ctx || !payload || !*payload || emocon_skip_delivery_for_test(ctx, payload[0] == '1')) return;
    const char *t1 = strchr(payload, '\t');
    if (!t1) return;
    const char *t2 = strchr(t1 + 1, '\t');
    if (!t2) return;
    bool should_close = (payload[0] == '1');
    bool want_restore = (t1[1] == '1');
    const char *txt = t2 + 1;
    size_t len = strlen(txt);
    if (len == 0 || !g_utf8_validate(txt, (gssize)len, NULL)) return;
    if (emocon_text_needs_clipboard_paste(txt, len)) {
        emocon_deliver_clipboard_text(
            ctx, txt, should_close, want_restore && ctx->gif_restore_clipboard, "Clean text pasted ✓");
    } else {
        emocon_deliver_text(ctx, txt, should_close);
    }
}

static void deliver_clip_file(AppCtx *ctx, const char *payload) {
    if (!ctx || !payload || !*payload || emocon_skip_delivery_for_test(ctx, payload[0] == '1')) return;
    const char *tab = strchr(payload, '\t');
    if (!tab) return;
    bool should_close = (payload[0] == '1');
    const char *path = tab + 1;
    char *contents = NULL;
    gsize len = 0;
    if (!g_file_get_contents(path, &contents, &len, NULL) || !contents || len == 0) {
        g_free(contents);
        return;
    }
    if (g_utf8_validate(contents, (gssize)len, NULL)) {
        if (!emocon_text_needs_clipboard_paste(contents, (size_t)len)) {
            /* Short single-line clipboard entries keep zero-clipboard atomic insertion */
            emocon_deliver_text(ctx, contents, should_close);
        } else {
            /* Multiline, tabbed, or >2 KB clipboard entries bypass Wayland IME commit_string
             * limits/newline mangling via clean text/plain clipboard paste. */
            emocon_deliver_clipboard_text(ctx, contents, should_close, false, "Pasted ✓");
        }
    }
    g_free(contents);
}

static bool edit_file_stat(const char *path, guint64 *out_mtime, goffset *out_size) {
    if (!path || !*path) return false;
    GFile *f = g_file_new_for_path(path);
    GFileInfo *fi = g_file_query_info(
        f,
        G_FILE_ATTRIBUTE_TIME_MODIFIED "," G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC "," G_FILE_ATTRIBUTE_STANDARD_SIZE,
        G_FILE_QUERY_INFO_NONE, NULL, NULL);
    g_object_unref(f);
    if (!fi) return false;
    guint64 sec = g_file_info_get_attribute_uint64(fi, G_FILE_ATTRIBUTE_TIME_MODIFIED);
    guint32 usec = g_file_info_get_attribute_uint32(fi, G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC);
    goffset sz = g_file_info_get_size(fi);
    g_object_unref(fi);
    if (out_mtime) *out_mtime = sec * 1000000ULL + (guint64)usec;
    if (out_size) *out_size = sz;
    return true;
}

static gboolean flush_edit_file_changed_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->edit_debounce_id = 0;
    if (!ctx->running || !ctx->edit_path || !ctx->edit_watch_key || !ctx->edit_watch_key[0]) return G_SOURCE_REMOVE;
    edit_file_stat(ctx->edit_path, &ctx->edit_last_mtime, &ctx->edit_last_size);
    if (ctx->edit_is_clip) {
        char *ep = emocon_escape_tsv(ctx->edit_path);
        emocon_queue_cmdf(ctx, "UPDATECLIP_FILE\t%s\t%s", ctx->edit_watch_key, ep);
        g_free(ep);
    } else {
        char *et = emocon_escape_tsv(ctx->edit_watch_key);
        char *ep = emocon_escape_tsv(ctx->edit_path);
        emocon_queue_cmdf(ctx, "UPDATESNIP_FILE\t%s\t%s", et, ep);
        g_free(et);
        g_free(ep);
    }
    return G_SOURCE_REMOVE;
}

void emocon_flush_pending_edit(AppCtx *ctx) {
    if (!ctx || !ctx->edit_path || !ctx->edit_watch_key || !ctx->edit_watch_key[0]) return;
    bool dirty = (ctx->edit_debounce_id != 0);
    if (!dirty) {
        guint64 mt = 0;
        goffset sz = 0;
        if (edit_file_stat(ctx->edit_path, &mt, &sz)
            && (mt != ctx->edit_last_mtime || sz != ctx->edit_last_size)) {
            dirty = true;
        }
    }
    if (!dirty) return;
    if (ctx->edit_debounce_id) {
        g_source_remove(ctx->edit_debounce_id);
        ctx->edit_debounce_id = 0;
    }
    flush_edit_file_changed_cb(ctx);
}

static void on_edit_file_changed(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent ev, gpointer data) {
    (void)m; (void)f; (void)o;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->running || !ctx->edit_path || !ctx->edit_watch_key || !ctx->edit_watch_key[0]) return;
    if (ev == G_FILE_MONITOR_EVENT_CHANGED
        || ev == G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT
        || ev == G_FILE_MONITOR_EVENT_CREATED
        || ev == G_FILE_MONITOR_EVENT_MOVED_IN
        || ev == G_FILE_MONITOR_EVENT_RENAMED) {
        if (ctx->edit_debounce_id) g_source_remove(ctx->edit_debounce_id);
        ctx->edit_debounce_id = g_timeout_add(90, flush_edit_file_changed_cb, ctx);
    }
}

void emocon_open_in_editor(AppCtx *ctx, const char *path, bool is_clip, const char *watch_key) {
    if (!ctx || !path || !*path) return;
    emocon_flush_pending_edit(ctx);
    if (ctx->edit_monitor) {
        g_object_unref(ctx->edit_monitor);
        ctx->edit_monitor = NULL;
    }
    g_free(ctx->edit_path);
    ctx->edit_path = NULL;
    g_free(ctx->edit_watch_key);
    ctx->edit_watch_key = NULL;
    ctx->edit_is_clip = false;

    if (watch_key && *watch_key) {
        ctx->edit_path = g_strdup(path);
        ctx->edit_watch_key = g_strdup(watch_key);
        ctx->edit_is_clip = is_clip;
        ctx->edit_last_mtime = 0;
        ctx->edit_last_size = 0;
        edit_file_stat(path, &ctx->edit_last_mtime, &ctx->edit_last_size);
        GFile *ef = g_file_new_for_path(path);
        ctx->edit_monitor = g_file_monitor_file(ef, G_FILE_MONITOR_NONE, NULL, NULL);
        if (ctx->edit_monitor) {
            g_signal_connect(ctx->edit_monitor, "changed", G_CALLBACK(on_edit_file_changed), ctx);
        }
        g_object_unref(ef);
    }

    bool launched = false;
#ifdef __linux__
    /* Use XDG Desktop Portal OpenURI.OpenFile with an open FD so BOTH native and
     * sandboxed Flatpak default apps get sandbox access to ~/.cache/emocon/
     * without hardcoding any application names. */
    bool is_img = g_str_has_suffix(path, ".png") || g_str_has_suffix(path, ".jpg")
        || g_str_has_suffix(path, ".jpeg") || g_str_has_suffix(path, ".gif");
    int fd = open(path, (is_img ? O_RDONLY : O_RDWR) | O_CLOEXEC);
    if (fd < 0) fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        GError *err = NULL;
        GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
        if (err) { g_error_free(err); err = NULL; }
        if (bus) {
            GUnixFDList *fd_list = g_unix_fd_list_new();
            gint idx = g_unix_fd_list_append(fd_list, fd, &err);
            if (err) { g_error_free(err); err = NULL; }
            if (idx >= 0) {
                GVariantBuilder opts;
                g_variant_builder_init(&opts, G_VARIANT_TYPE("a{sv}"));
                g_variant_builder_add(&opts, "{sv}", "writable", g_variant_new_boolean(!is_img));
                GVariant *res = g_dbus_connection_call_with_unix_fd_list_sync(
                    bus,
                    "org.freedesktop.portal.Desktop",
                    "/org/freedesktop/portal/desktop",
                    "org.freedesktop.portal.OpenURI",
                    "OpenFile",
                    g_variant_new("(sha{sv})", "", idx, &opts),
                    G_VARIANT_TYPE("(o)"),
                    G_DBUS_CALL_FLAGS_NONE,
                    3000,
                    fd_list,
                    NULL,
                    NULL,
                    &err);
                if (res) {
                    launched = true;
                    g_variant_unref(res);
                }
                if (err) { g_error_free(err); err = NULL; }
            }
            g_object_unref(fd_list);
            g_object_unref(bus);
        }
        close(fd);
    }
#endif
    if (!launched) {
        GFile *gf = g_file_new_for_path(path);
        GtkFileLauncher *fl = gtk_file_launcher_new(gf);
        gtk_file_launcher_launch(fl, GTK_WINDOW(ctx->win), NULL, NULL, NULL);
        g_object_unref(fl);
        g_object_unref(gf);
    }
}

/* File dialogs can finish successfully after the picker has already closed.
 * The callback holds a reference to the token and may outlive AppCtx. */
void emocon_cancel_file_dialog(AppCtx *ctx) {
    if (!ctx->file_dialog_cancel) return;
    g_cancellable_cancel(ctx->file_dialog_cancel);
    g_clear_object(&ctx->file_dialog_cancel);
}

GCancellable *emocon_begin_file_dialog(AppCtx *ctx) {
    emocon_cancel_file_dialog(ctx);
    ctx->file_dialog_cancel = g_cancellable_new();
    g_object_set_data(G_OBJECT(ctx->file_dialog_cancel), "owner", ctx);
    return ctx->file_dialog_cancel;
}

AppCtx *emocon_finish_file_dialog(GCancellable *cancel) {
    if (g_cancellable_is_cancelled(cancel)) return NULL;
    AppCtx *ctx = g_object_get_data(G_OBJECT(cancel), "owner");
    if (!ctx || ctx->file_dialog_cancel != cancel) return NULL;
    g_clear_object(&ctx->file_dialog_cancel);
    return ctx->running && ctx->win && gtk_widget_get_visible(ctx->win) ? ctx : NULL;
}

/* Blood dispatches and replies synchronously after take_cmd. A queued read can
 * still be superseded before that point (including in one GTK iteration). */
void emocon_cancel_snip_request(AppCtx *ctx) {
    if (!ctx) return;
    if (ctx->snip_read_cmd && g_queue_remove(&ctx->cmd_queue, ctx->snip_read_cmd))
        g_free(ctx->snip_read_cmd);
    ctx->snip_read_cmd = NULL;
    ctx->pending_body_kind[0] = '\0';
    ctx->pending_body_preview = false;
    if (ctx->template_cancel) {
        g_cancellable_cancel(ctx->template_cancel);
        g_clear_object(&ctx->template_cancel);
    }
    g_clear_pointer(&ctx->template_pending_title, g_free);
    ctx->template_pending_should_close = false;
    ctx->template_pending_strip_md = false;
    ctx->template_pending_needs_clip = false;
}

static void deliver_expanded_text(AppCtx *ctx, const char *text, bool should_close) {
    if (!ctx || !text || !*text) return;
    if (emocon_text_needs_clipboard_paste(text, strlen(text))) {
        emocon_deliver_clipboard_text(ctx, text, should_close, ctx->gif_restore_clipboard, "Snippet pasted ✓");
    } else {
        emocon_deliver_text(ctx, text, should_close);
    }
}

static void queue_snip_expand(AppCtx *ctx, const char *title, const char *clip, const char *vars) {
    GDateTime *now = g_date_time_new_now_local();
    char *date = g_date_time_format(now, "%Y-%m-%d");
    char *time_str = g_date_time_format(now, "%H:%M");
    char *et = emocon_escape_tsv(title);
    char *ec = emocon_escape_tsv(clip);
    char *cmd = g_strdup_printf("%s\t%s\t%s\t%s\t%s%s%s",
        ctx->template_pending_strip_md ? "SNIP_EXPAND_CLEAN" : "SNIP_EXPAND", et, ec, date, time_str,
        vars && *vars ? "\t" : "", vars ? vars : "");
    if (strlen(cmd) <= EMOCON_MAX_CMD_BYTES) {
        emocon_queue_cmd(ctx, cmd);
        ctx->snip_read_cmd = g_queue_peek_tail(&ctx->cmd_queue);
    } else {
        emocon_cancel_snip_request(ctx);
        if (ctx->footer_label) gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Template input is too large");
    }
    g_free(cmd);
    g_free(et);
    g_free(ec);
    g_free(date);
    g_free(time_str);
    g_date_time_unref(now);
}

typedef struct {
    AppCtx *ctx;
    GCancellable *cancel;
    uint64_t generation;
    char *title;
    char *vars;
} TemplateRead;

static void on_template_clip_ready(GObject *source, GAsyncResult *result, gpointer data) {
    TemplateRead *job = data;
    char *clip = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), result, NULL);
    AppCtx *ctx = job->ctx;
    /* Cancellation is checked before touching the potentially freed AppCtx. */
    if (!g_cancellable_is_cancelled(job->cancel) && ctx->template_cancel == job->cancel) {
        g_clear_object(&ctx->template_cancel);
        if (ctx->running && ctx->show_generation == job->generation && ctx->win
            && gtk_widget_get_visible(ctx->win) && !ctx->in_editor && !ctx->in_settings) {
            queue_snip_expand(ctx, job->title, clip, job->vars);
        } else {
            emocon_cancel_snip_request(ctx);
        }
    }
    g_free(clip);
    g_object_unref(job->cancel);
    g_free(job->title);
    g_free(job->vars);
    g_free(job);
}

void emocon_request_snip_expand_and_deliver(AppCtx *ctx, const char *title, bool needs_clip,
                                           const char *vars_tsv, bool should_close, bool strip_md) {
    if (!ctx || !ctx->running || !title || !*title) return;
    emocon_cancel_snip_request(ctx);
    ctx->template_pending_title = g_strdup(title);
    ctx->template_pending_should_close = should_close;
    ctx->template_pending_strip_md = strip_md;
    ctx->template_pending_needs_clip = needs_clip;
    GdkDisplay *display = needs_clip && !emocon_delivery_disabled_for_test() ? gdk_display_get_default() : NULL;
    if (!display) {
        queue_snip_expand(ctx, title, "", vars_tsv);
        return;
    }
    ctx->template_cancel = g_cancellable_new();
    TemplateRead *job = g_new0(TemplateRead, 1);
    job->ctx = ctx;
    job->cancel = g_object_ref(ctx->template_cancel);
    job->generation = ctx->show_generation;
    job->title = g_strdup(title);
    job->vars = g_strdup(vars_tsv);
    gdk_clipboard_read_text_async(gdk_display_get_clipboard(display), job->cancel, on_template_clip_ready, job);
}

static void pick_plain_snip(AppCtx *ctx, const char *title, const char *body, bool should_close, bool strip_md) {
    char *ev = emocon_escape_tsv(title);
    if (strip_md) {
        emocon_queue_cmdf(ctx, "SNIP_PICK_CLEAN\t%s\t%d", ev, should_close ? 1 : 0);
    } else {
        emocon_queue_cmdf(ctx, "RECENT\tsnippet\t%s", ev);
        deliver_expanded_text(ctx, body, should_close);
    }
    g_free(ev);
}

void emocon_pick_snip(AppCtx *ctx, const char *title, const char *body, bool should_close, bool strip_md) {
    if (!ctx || !title || !body) return;
    emocon_gif_invalidate_snapshot(ctx);
    emocon_cancel_snip_request(ctx);
    if (!strstr(body, "{{")) {
        pick_plain_snip(ctx, title, body, should_close, strip_md);
        return;
    }
    ctx->template_pending_title = g_strdup(title);
    ctx->template_pending_should_close = should_close;
    ctx->template_pending_strip_md = strip_md;
    g_autofree char *escaped = emocon_escape_tsv(title);
    emocon_queue_cmdf(ctx, "SNIP_TEMPLATE_CHECK\t%s", escaped);
    ctx->snip_read_cmd = g_queue_peek_tail(&ctx->cmd_queue);
}

static void trigger_cell_pick(GtkWidget *btn, CellData *d, bool via_enter, bool shift_held, bool alt_held) {
    if (!d) return;
    if (strncmp(d->kind, "trash_", 6) == 0) {
        if (d->ctx && d->ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(d->ctx->footer_label), "In Trash — click Restore (↶) or Delete forever (🗑)");
        }
        return;
    }
    emocon_dismiss_action_sheet(d->ctx);
    emocon_gif_invalidate_snapshot(d->ctx);
    bool should_close = emocon_blood_should_close_pick(
        d->ctx->close_on_pick ? 1 : 0,
        d->ctx->close_on_enter ? 1 : 0,
        via_enter ? 1 : 0,
        shift_held ? 1 : 0) != 0;
    bool want_strip_md = (d->ctx->strip_markdown_paste != alt_held);
    if (btn) {
        gtk_widget_add_css_class(btn, "emocon-cell-flash");
        g_timeout_add(130, clear_cell_flash_cb, g_object_ref(btn));
    }
    if (strcmp(d->kind, "gif_online") == 0) {
        char tbuf[384];
        if (d->hover && d->hover[0] && d->ctx->query[0]) {
            snprintf(tbuf, sizeof(tbuf), "%s, %s, online", d->hover, d->ctx->query);
        } else if (d->ctx->query[0]) {
            snprintf(tbuf, sizeof(tbuf), "%s, online", d->ctx->query);
        } else if (d->hover && d->hover[0]) {
            snprintf(tbuf, sizeof(tbuf), "%s, online", d->hover);
        } else {
            snprintf(tbuf, sizeof(tbuf), "online");
        }
        emocon_gif_download_and_deliver_url(d->ctx, d->chars, d->val_id, "Reactions", tbuf, should_close);
        return;
    }
    if (strcmp(d->kind, "gif") == 0) {
        emocon_queue_cmdf(d->ctx, "GIF_PICK\t%s\t%d\t", d->val_id, should_close ? 1 : 0);
        return;
    }
    if (strcmp(d->kind, "clip") == 0 || strcmp(d->kind, "archive_clip") == 0) {
        emocon_flush_pending_edit(d->ctx);
        emocon_queue_cmdf(d->ctx, "CLIP_PICK\t%s\t%d\t%d", d->val_id, should_close ? 1 : 0, want_strip_md ? 1 : 0);
        return;
    }
    if (strcmp(d->kind, "clip_img") == 0 || strcmp(d->kind, "archive_clip_img") == 0) {
        emocon_queue_cmdf(d->ctx, "CLIP_PICK_IMG\t%s\t%d", d->val_id, should_close ? 1 : 0);
        return;
    }
    if (strcmp(d->kind, "snippet_img") == 0) {
        char *ev = emocon_escape_tsv(d->val_id);
        emocon_queue_cmdf(d->ctx, "RECENT\tsnippet\t%s", ev);
        g_free(ev);
        deliver_clip_image(d->ctx, d->chars, should_close);
        return;
    }
    AppCtx *ctx = d->ctx;
    if (strcmp(d->kind, "snippet") == 0) {
        emocon_pick_snip(ctx, d->val_id, d->chars, should_close, want_strip_md);
        return;
    }
    bool was_default_emoji = (strcmp(ctx->page, "emoji") == 0 && ctx->query[0] == '\0'
        && strcmp(ctx->active_cat, EMOJI_CATS[0]) == 0);
    char *ev = emocon_escape_tsv(d->val_id);
    emocon_queue_cmdf(ctx, "RECENT\t%s\t%s", d->kind, ev);
    g_free(ev);
    emocon_deliver_text(ctx, d->chars, should_close);
    if (was_default_emoji && (!should_close || ctx->keep_in_background)) {
        emocon_request_recents(ctx);
    }
}

static void on_cell_clicked(GtkButton *btn, gpointer user_data) {
    CellData *d = (CellData *)user_data;
    bool shift = false;
    bool alt = false;
    GdkDisplay *disp = gdk_display_get_default();
    if (disp) {
        GdkSeat *seat = gdk_display_get_default_seat(disp);
        GdkDevice *kb = seat ? gdk_seat_get_keyboard(seat) : NULL;
        if (kb) {
            GdkModifierType m = gdk_device_get_modifier_state(kb);
            shift = (m & GDK_SHIFT_MASK) != 0;
            alt = (m & GDK_ALT_MASK) != 0;
        }
    }
    trigger_cell_pick(btn ? GTK_WIDGET(btn) : NULL, d, false, shift, alt);
}

static void scroll_nav_cell_into_view(AppCtx *ctx, GtkWidget *cur);

void emocon_select_nav_cell(AppCtx *ctx, int idx, bool scroll_into_view) {
    if (!ctx || !ctx->nav_cells || ctx->nav_cells->len == 0) {
        if (ctx) ctx->sel_idx = -1;
        return;
    }
    int n = (int)ctx->nav_cells->len;
    if (idx < 0) idx = 0;
    if (idx >= n) idx = n - 1;
    if (ctx->sel_idx >= 0 && ctx->sel_idx < n) {
        GtkWidget *prev = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, ctx->sel_idx));
        if (prev) gtk_widget_remove_css_class(prev, "emocon-cell-selected");
    }
    ctx->sel_idx = idx;
    GtkWidget *cur = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, idx));
    if (!cur) return;
    gtk_widget_add_css_class(cur, "emocon-cell-selected");
    CellData *d = (CellData *)g_object_get_data(G_OBJECT(cur), "cell_data");
    if (d && ctx->footer_label) {
        char msg[192];
        if (strcmp(d->kind, "trash_gif") == 0 || strcmp(d->kind, "gif") == 0) {
            snprintf(msg, sizeof(msg), "%s", d->hover);
        } else if (strcmp(d->kind, "gif_online") == 0) {
            snprintf(msg, sizeof(msg), "%s · Enter or Click to save & paste", d->val_id);
        } else if (strncmp(d->kind, "trash_", 6) == 0) {
            snprintf(msg, sizeof(msg), "In Trash (%s) · Use Restore or Delete forever", d->hover);
        } else if (strcmp(d->kind, "snippet_img") == 0) {
            snprintf(msg, sizeof(msg), "%s  (%s) · Enter to paste", d->val_id, d->hover);
        } else if (strcmp(d->kind, "snippet") == 0) {
            snprintf(msg, sizeof(msg), "%s  (%s) · Enter to insert", d->val_id, d->hover);
        } else if (strcmp(d->kind, "clip_img") == 0 || strcmp(d->kind, "archive_clip_img") == 0) {
            snprintf(msg, sizeof(msg), "Image  (%s) · Enter to paste", d->hover);
        } else {
            snprintf(msg, sizeof(msg), "%s  %s", d->chars, d->hover);
        }
        emocon_utf8_truncate(msg, sizeof(msg) - 1);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
    }
    if (scroll_into_view) scroll_nav_cell_into_view(ctx, cur);
    emocon_gif_sync_playback(ctx);
}

static void scroll_nav_cell_into_view(AppCtx *ctx, GtkWidget *cur) {
    if (ctx->scroll && ctx->content_box) {
        graphene_point_t pt;
        if (gtk_widget_compute_point(cur, ctx->content_box, &GRAPHENE_POINT_INIT(0.0f, 0.0f), &pt)) {
            GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
            if (adj) {
                double top = gtk_adjustment_get_value(adj);
                double page = gtk_adjustment_get_page_size(adj);
                double h = (double)gtk_widget_get_height(cur);
                if (h < 32.0) h = 44.0;
                if ((double)pt.y < top + 8.0) {
                    gtk_adjustment_set_value(adj, fmax(0.0, (double)pt.y - 8.0));
                } else if ((double)pt.y + h > top + page - 8.0) {
                    double max_v = fmax(0.0, gtk_adjustment_get_upper(adj) - page);
                    gtk_adjustment_set_value(adj, fmin(max_v, (double)pt.y + h - page + 8.0));
                }
            }
        }
    }
}

void emocon_request_card_body(AppCtx *ctx, const char *kind, const char *id, bool preview, bool clean) {
    if (!ctx || !kind || !id || ctx->in_editor) return;
    g_autofree char *escaped = emocon_escape_tsv(id);
    g_autofree char *source = g_strdup(kind);
    emocon_flush_pending_edit(ctx);
    emocon_dismiss_action_sheet(ctx);
    ctx->pending_body_preview = preview;
    g_strlcpy(ctx->pending_body_kind, source, sizeof(ctx->pending_body_kind));
    if (strcmp(source, "snippet") == 0)
        emocon_queue_cmdf(ctx, "SNIP_GET_BODY\t%s", escaped);
    else
        emocon_queue_cmdf(ctx, "CLIP_GET_BODY\t%s\t%d", escaped, clean);
    ctx->snip_read_cmd = g_queue_peek_tail(&ctx->cmd_queue);
}

static bool quicklook_cell(CellData *cd) {
    if (!cd) return false;
    if (strcmp(cd->kind, "snippet_img") == 0 || strcmp(cd->kind, "clip_img") == 0
        || strcmp(cd->kind, "archive_clip_img") == 0) {
        const char *title = strcmp(cd->kind, "snippet_img") == 0 ? cd->val_id : "Clipboard image";
        emocon_open_quicklook_sheet(cd->ctx, cd->kind, cd->val_id, title, cd->chars, true);
    } else if (strcmp(cd->kind, "snippet") == 0 || strcmp(cd->kind, "clip") == 0
               || strcmp(cd->kind, "archive_clip") == 0) {
        emocon_request_card_body(cd->ctx, cd->kind, cd->val_id, true, false);
    } else {
        return false;
    }
    return true;
}

static void on_content_right_click(GtkGestureClick *g, int n_press, double x, double y, gpointer user_data) {
    (void)g; (void)n_press;
    AppCtx *ctx = (AppCtx *)user_data;
    CellData *d = find_cell_data_at(ctx->content_box, x, y);
    if (d && strcmp(d->kind, "gif_online") == 0) {
        emocon_open_online_gif_sheet(ctx, d->val_id, d->chars, d->hover);
        return;
    }
    if (d && g_str_has_prefix(d->kind, "archive_clip")) {
        quicklook_cell(d);
        return;
    }
    if (d && strncmp(d->kind, "trash_", 6) != 0) {
        emocon_request_item_sheet(ctx, d->kind, d->val_id, d->chars, d->hover);
    }
}

static void on_content_motion(GtkEventControllerMotion *m, double x, double y, gpointer user_data) {
    (void)m;
    AppCtx *ctx = (AppCtx *)user_data;
    CellData *d = find_cell_data_at(ctx->content_box, x, y);
    if (d) {
        char msg[192];
        if (strcmp(d->kind, "trash_gif") == 0 || strcmp(d->kind, "gif") == 0) {
            snprintf(msg, sizeof(msg), "%s", d->hover);
        } else if (strcmp(d->kind, "gif_online") == 0) {
            snprintf(msg, sizeof(msg), "%s · Click to save & paste", d->val_id);
        } else if (strncmp(d->kind, "trash_", 6) == 0) {
            snprintf(msg, sizeof(msg), "In Trash (%s) · Click Restore or Delete forever", d->hover);
        } else if (strcmp(d->kind, "snippet_img") == 0) {
            snprintf(msg, sizeof(msg), "%s  (%s) · Click to paste", d->val_id, d->hover);
        } else if (strcmp(d->kind, "clip_img") == 0 || strcmp(d->kind, "archive_clip_img") == 0) {
            snprintf(msg, sizeof(msg), "Image  (%s) · Click to paste", d->hover);
        } else {
            snprintf(msg, sizeof(msg), "%s  %s", d->chars, d->hover);
        }
        emocon_utf8_truncate(msg, sizeof(msg) - 1);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
        gtk_widget_add_css_class(ctx->footer_label, "active");
    } else {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Ctrl+Arrows to move · Enter to pick · Right-click for more");
        gtk_widget_remove_css_class(ctx->footer_label, "active");
    }
}

static void on_content_leave(GtkEventControllerMotion *m, gpointer user_data) {
    (void)m;
    AppCtx *ctx = (AppCtx *)user_data;
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Ctrl+Arrows to move · Enter to pick · Right-click for more");
    gtk_widget_remove_css_class(ctx->footer_label, "active");
}

static void on_toggle_recents_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    ctx->recents_expanded = !ctx->recents_expanded;
    emocon_set_setting(ctx, "recents_expanded", ctx->recents_expanded ? "1" : "0");
    emocon_request_recents(ctx);
}

static void on_add_snippet_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    emocon_open_add_snippet_sheet((AppCtx *)data);
}

static void on_add_text_snippet_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    emocon_open_add_text_snippet_sheet((AppCtx *)data);
}

static void on_add_gif_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    emocon_open_add_gif_sheet((AppCtx *)data);
}

static void on_empty_gif_trash_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_queue_cmd(ctx, "GIF_TRASH_EMPTY");
    snprintf(ctx->active_cat, sizeof(ctx->active_cat), "All");
    emocon_request_chips(ctx, "gifs");
    emocon_request_view(ctx, false);
}

static void on_clip_notice_dismiss(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    ctx->clipboard_notice_seen = true;
    emocon_set_setting(ctx, "clipboard_notice_seen", "1");
    emocon_request_view(ctx, true);
}

static void on_clip_notice_turn_off(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || ctx->config_read_only) return;
    ctx->clipboard_enabled = false;
    emocon_cancel_clip_reads(ctx);
    ctx->clipboard_notice_seen = true;
    emocon_set_setting(ctx, "clipboard_notice_seen", "1");
    emocon_set_setting(ctx, "clipboard_enabled", "0");
    emocon_sync_settings_ui(ctx);
    emocon_request_view(ctx, false);
}

static void on_clip_notice_manage(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    ctx->clipboard_notice_seen = true;
    emocon_set_setting(ctx, "clipboard_notice_seen", "1");
    emocon_show_settings_tab(ctx, "media");
}

static void on_clear_clip_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_flush_pending_edit(ctx);
    emocon_clear_thumb_cache(ctx);
    emocon_queue_cmd(ctx, "CLIP_CLEAR");
    emocon_request_view(ctx, false);
}

static void on_empty_archive_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = data;
    emocon_clear_thumb_cache(ctx);
    emocon_queue_cmd(ctx, "ARCHIVE_EMPTY");
}

static void on_empty_trash_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_flush_pending_edit(ctx);
    emocon_clear_thumb_cache(ctx);
    emocon_queue_cmd(ctx, "TRASH_EMPTY");
    snprintf(ctx->active_cat, sizeof(ctx->active_cat), "Inbox");
    emocon_request_chips(ctx, "snippets");
    emocon_request_view(ctx, false);
}

static void request_history_step(AppCtx *ctx, const char *op) {
    /* Follow the card through a reorder, including an immediate undo/redo. */
    if (!strcmp(ctx->page, "snippets") && ctx->nav_cells && ctx->sel_idx >= 0 &&
        ctx->sel_idx < (int)ctx->nav_cells->len && !ctx->pending_select_val_id) {
        GtkWidget *card = g_ptr_array_index(ctx->nav_cells, ctx->sel_idx);
        CellData *cell = g_object_get_data(G_OBJECT(card), "cell_data");
        if (cell && (!strcmp(cell->kind, "snippet") || !strcmp(cell->kind, "snippet_img")))
            ctx->pending_select_val_id = g_strdup(cell->val_id);
    }
    emocon_queue_cmd(ctx, op);
    emocon_request_chips(ctx, ctx->page);
    emocon_request_view(ctx, true);
}

static void on_undo_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    request_history_step(data, "UNDO");
}

static void on_redo_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    request_history_step(data, "REDO");
}

typedef struct {
    AppCtx *ctx;
    char kind[24];
    char *val_id;
    char tip[64];
    bool target_pinned;
} CardActionData;

static void card_action_free(gpointer p, GClosure *c) {
    (void)c;
    CardActionData *ad = (CardActionData *)p;
    if (ad) {
        g_free(ad->val_id);
        g_free(ad);
    }
}

static void on_card_icon_enter(GtkEventControllerMotion *m, double x, double y, gpointer data) {
    (void)m; (void)x; (void)y;
    CardActionData *ad = (CardActionData *)data;
    if (ad && ad->ctx && ad->ctx->footer_label && ad->tip[0]) {
        gtk_label_set_text(GTK_LABEL(ad->ctx->footer_label), ad->tip);
        gtk_widget_add_css_class(ad->ctx->footer_label, "active");
    }
}

static void on_card_pin_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    CardActionData *ad = (CardActionData *)data;
    if (!ad) return;
    emocon_flush_pending_edit(ad->ctx);
    const char *pk = (strcmp(ad->kind, "snippet_img") == 0) ? "snippet" : ad->kind;
    char *ev = emocon_escape_tsv(ad->val_id);
    emocon_queue_cmdf(ad->ctx, "PIN\t%s\t%s\t%d", pk, ev, ad->target_pinned ? 1 : 0);
    g_free(ev);
    emocon_request_view(ad->ctx, true);
}

static void on_card_preview_clicked(GtkButton *btn, gpointer data) {
    CardActionData *ad = data;
    const char *path = g_object_get_data(G_OBJECT(btn), "preview-image");
    if (path) {
        const char *title = !strcmp(ad->kind, "snippet_img") ? ad->val_id : "Clipboard image";
        emocon_open_quicklook_sheet(ad->ctx, ad->kind, ad->val_id, title, path, true);
    } else {
        emocon_request_card_body(ad->ctx, ad->kind, ad->val_id, true, false);
    }
}

static void on_card_edit_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    CardActionData *ad = data;
    emocon_request_card_body(ad->ctx, ad->kind, ad->val_id, false, false);
}

static void on_card_archive_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    CardActionData *ad = data;
    emocon_flush_pending_edit(ad->ctx);
    emocon_queue_cmdf(ad->ctx, "CLIP_ARCHIVE\t%s", ad->val_id);
}

static void on_card_del_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    CardActionData *ad = (CardActionData *)data;
    if (!ad) return;
    emocon_flush_pending_edit(ad->ctx);
    if (g_str_has_prefix(ad->kind, "archive_clip")) {
        emocon_queue_cmdf(ad->ctx, "ARCHIVE_DELETE\t%s", ad->val_id);
        return;
    }
    if (strcmp(ad->kind, "trash_gif") == 0) {
        emocon_queue_cmdf(ad->ctx, "GIF_TRASH_PURGE\t%s", ad->val_id);
        emocon_request_chips(ad->ctx, ad->ctx->page);
        emocon_request_view(ad->ctx, true);
        gtk_label_set_text(GTK_LABEL(ad->ctx->footer_label), "Removed GIF from Trash");
    } else if (strcmp(ad->kind, "gif") == 0) {
        emocon_queue_cmdf(ad->ctx, "GIF_DEL\t%s", ad->val_id);
        emocon_request_chips(ad->ctx, ad->ctx->page);
        emocon_request_view(ad->ctx, true);
        gtk_label_set_text(GTK_LABEL(ad->ctx->footer_label), "Moved GIF to Trash · Ctrl+Z to undo");
    } else if (strcmp(ad->kind, "trash_snip") == 0 || strcmp(ad->kind, "trash_snip_img") == 0
        || strcmp(ad->kind, "trash_clip") == 0 || strcmp(ad->kind, "trash_clip_img") == 0) {
        char *ev = emocon_escape_tsv(ad->val_id);
        emocon_queue_cmdf(ad->ctx, "TRASH_PURGE\t%s\t%s", ad->kind, ev);
        g_free(ev);
        emocon_request_chips(ad->ctx, ad->ctx->page);
        emocon_request_view(ad->ctx, true);
        gtk_label_set_text(GTK_LABEL(ad->ctx->footer_label), "Removed from Trash");
    } else if (strcmp(ad->kind, "clip") == 0 || strcmp(ad->kind, "clip_img") == 0) {
        emocon_queue_cmdf(ad->ctx, "CLIP_DEL\t%s", ad->val_id);
        emocon_request_chips(ad->ctx, ad->ctx->page);
        emocon_request_view(ad->ctx, true);
        gtk_label_set_text(GTK_LABEL(ad->ctx->footer_label), "Moved to Trash · Ctrl+Z to undo");
    } else {
        char *ev = emocon_escape_tsv(ad->val_id);
        emocon_queue_cmdf(ad->ctx, "DELSNIP\t%s", ev);
        g_free(ev);
        emocon_request_chips(ad->ctx, ad->ctx->page);
        emocon_request_view(ad->ctx, true);
        gtk_label_set_text(GTK_LABEL(ad->ctx->footer_label), "Moved to Trash · Ctrl+Z to undo");
    }
}

static void on_card_restore_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    CardActionData *ad = (CardActionData *)data;
    if (!ad) return;
    if (g_str_has_prefix(ad->kind, "archive_clip")) {
        emocon_queue_cmdf(ad->ctx, "ARCHIVE_RESTORE\t%s", ad->val_id);
        return;
    }
    if (strcmp(ad->kind, "trash_gif") == 0) {
        emocon_queue_cmdf(ad->ctx, "GIF_TRASH_RESTORE\t%s", ad->val_id);
        emocon_request_chips(ad->ctx, ad->ctx->page);
        emocon_request_view(ad->ctx, true);
        gtk_label_set_text(GTK_LABEL(ad->ctx->footer_label), "GIF restored ✓");
        return;
    }
    char *ev = emocon_escape_tsv(ad->val_id);
    emocon_queue_cmdf(ad->ctx, "TRASH_RESTORE\t%s\t%s", ad->kind, ev);
    g_free(ev);
    emocon_request_chips(ad->ctx, ad->ctx->page);
    emocon_request_view(ad->ctx, true);
    gtk_label_set_text(GTK_LABEL(ad->ctx->footer_label), "Restored ✓");
}

/* ---- Snips drag-and-drop reorder & drag-onto-category-chip (strictly in-process GBoxed) ---- */

typedef struct {
    AppCtx *ctx;
    char *title;
    bool is_clip;
    bool is_image;
} EmoconSnipDrag;

static gpointer emocon_snip_drag_copy(gpointer p) {
    const EmoconSnipDrag *src = (const EmoconSnipDrag *)p;
    if (!src) return NULL;
    EmoconSnipDrag *d = g_new0(EmoconSnipDrag, 1);
    d->ctx = src->ctx;
    d->is_clip = src->is_clip;
    d->is_image = src->is_image;
    d->title = g_strdup(src->title);
    return d;
}

static void emocon_snip_drag_free(gpointer p) {
    EmoconSnipDrag *d = (EmoconSnipDrag *)p;
    if (!d) return;
    g_free(d->title);
    g_free(d);
}

static GType emocon_snip_drag_get_type(void) {
    static gsize gtype_id = 0;
    if (g_once_init_enter(&gtype_id)) {
        GType t = g_boxed_type_register_static("EmoconSnipDrag", emocon_snip_drag_copy, emocon_snip_drag_free);
        g_once_init_leave(&gtype_id, t);
    }
    return (GType)gtype_id;
}

static void snip_drag_payload_free(gpointer p, GClosure *c) {
    (void)c;
    emocon_snip_drag_free(p);
}

static GdkContentProvider *on_snip_drag_prepare(GtkDragSource *src, double x, double y, gpointer data) {
    (void)src; (void)x; (void)y;
    const EmoconSnipDrag *payload = (const EmoconSnipDrag *)data;
    if (!payload || !payload->ctx || !payload->title || !*payload->title) return NULL;
    GValue val = G_VALUE_INIT;
    g_value_init(&val, emocon_snip_drag_get_type());
    g_value_set_boxed(&val, payload);
    GdkContentProvider *cp = gdk_content_provider_new_for_value(&val);
    g_value_unset(&val);
    return cp;
}

static void on_snip_drag_begin(GtkDragSource *src, GdkDrag *drag, gpointer data) {
    (void)drag;
    GtkWidget *card = GTK_WIDGET(data);
    if (card) {
        gtk_widget_add_css_class(card, "emocon-dragging");
        GdkPaintable *paint = gtk_widget_paintable_new(card);
        gtk_drag_source_set_icon(src, paint, 16, 16);
        g_object_unref(paint);
    }
}

static void on_snip_drag_end(GtkDragSource *src, GdkDrag *drag, gboolean delete_data, gpointer data) {
    (void)src; (void)drag; (void)delete_data;
    GtkWidget *card = GTK_WIDGET(data);
    if (card) {
        gtk_widget_remove_css_class(card, "emocon-dragging");
    }
}

/* The controller owns its destination title. A view refresh may detach it
 * from the card while the drag is in progress. */
static const EmoconSnipDrag *reorder_drag(AppCtx *ctx, const GValue *value, const char *dst) {
    if (!dst || !value || !G_VALUE_HOLDS(value, emocon_snip_drag_get_type())) return NULL;
    const EmoconSnipDrag *drag = g_value_get_boxed(value);
    if (!drag || drag->ctx != ctx || drag->is_clip || !drag->title || !*drag->title || !strcmp(drag->title, dst)
        || ctx->in_editor || ctx->in_settings || ctx->in_shortcuts || ctx->query[0] || strcmp(ctx->page, "snippets"))
        return NULL;
    return drag;
}

static GdkDragAction on_snip_drop_motion(GtkDropTarget *dt, double x, double y, gpointer data) {
    (void)x;
    GtkWidget *card = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(dt));
    if (!card) return 0;
    const GValue *value = gtk_drop_target_get_value(dt);
    if (!value) return GDK_ACTION_MOVE;
    if (!reorder_drag(data, value, g_object_get_data(G_OBJECT(dt), "dst-title"))) return 0;
    int h = gtk_widget_get_height(card);
    bool after = h > 0 && y >= (double)h * 0.5;
    gtk_widget_add_css_class(card, after ? "emocon-drop-after" : "emocon-drop-before");
    gtk_widget_remove_css_class(card, after ? "emocon-drop-before" : "emocon-drop-after");
    return GDK_ACTION_MOVE;
}

static void on_snip_drop_leave(GtkDropTarget *dt, gpointer data) {
    (void)data;
    GtkWidget *card = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(dt));
    if (card) {
        gtk_widget_remove_css_class(card, "emocon-drop-before");
        gtk_widget_remove_css_class(card, "emocon-drop-after");
    }
}

static gboolean on_snip_drop_accept(GtkDropTarget *dt, const GValue *value, double x, double y, gpointer data) {
    (void)x;
    GtkWidget *card = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(dt));
    if (!card) return FALSE;
    on_snip_drop_leave(dt, data);
    AppCtx *ctx = data;
    const char *dst = g_object_get_data(G_OBJECT(dt), "dst-title");
    const EmoconSnipDrag *drag = reorder_drag(ctx, value, dst);
    if (!drag) return FALSE;
    int h = gtk_widget_get_height(card);
    bool after = h > 0 && y >= (double)h * 0.5;
    g_autofree char *es = emocon_escape_tsv(drag->title);
    g_autofree char *ed = emocon_escape_tsv(dst);
    g_free(ctx->pending_select_val_id);
    ctx->pending_select_val_id = g_strdup(drag->title);
    g_autofree char *cat = emocon_escape_tsv(ctx->active_cat[0] ? ctx->active_cat : "Inbox");
    emocon_queue_cmdf(ctx, "REORDER_SNIP\t%s\t%s\t%d\t%s", es, ed, after ? 1 : 0, cat);
    emocon_request_view(ctx, true);
    return TRUE;
}

static bool chip_accepts_drag(AppCtx *ctx, const char *cat, const EmoconSnipDrag *drag) {
    if (!drag || drag->ctx != ctx || !drag->title || !*drag->title || !cat
        || ctx->in_editor || ctx->in_settings || ctx->in_shortcuts || strcmp(ctx->page, "snippets")) return false;
    if (!strcmp(cat, "Inbox")) return !drag->is_clip;
    if (!strcmp(cat, "Archive")) return drag->is_clip;
    return !strcmp(cat, "Pinned") || !strcmp(cat, "Trash") || emocon_is_snip_category(cat);
}

static GdkDragAction on_chip_drop_enter(GtkDropTarget *dt, double x, double y, gpointer data) {
    (void)x; (void)y;
    GtkWidget *chip = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(dt));
    if (!chip) return 0;
    const GValue *value = gtk_drop_target_get_value(dt);
    if (!value) return GDK_ACTION_MOVE; /* waiting for the local boxed payload */
    const char *cat = g_object_get_data(G_OBJECT(chip), "chip_name");
    if (!chip_accepts_drag(data, cat, g_value_get_boxed(value))) return 0;
    gtk_widget_add_css_class(chip, "emocon-chip-drop");
    return GDK_ACTION_MOVE;
}

static void on_chip_drop_leave(GtkDropTarget *dt, gpointer data) {
    (void)data;
    GtkWidget *chip = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(dt));
    if (chip) gtk_widget_remove_css_class(chip, "emocon-chip-drop");
}

static gboolean on_chip_drop_accept(GtkDropTarget *dt, const GValue *value, double x, double y, gpointer data) {
    (void)x; (void)y;
    GtkWidget *chip = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(dt));
    if (!chip || !value || !G_VALUE_HOLDS(value, emocon_snip_drag_get_type())) return FALSE;
    gtk_widget_remove_css_class(chip, "emocon-chip-drop");
    const EmoconSnipDrag *drag = g_value_get_boxed(value);
    const char *cat = g_object_get_data(G_OBJECT(chip), "chip_name");
    AppCtx *ctx = data;
    if (!chip_accepts_drag(ctx, cat, drag)) return FALSE;
    emocon_flush_pending_edit(ctx);
    char *es = emocon_escape_tsv(drag->title);
    if (strcmp(cat, "Pinned") == 0) {
        const char *kind = drag->is_clip ? (drag->is_image ? "clip_img" : "clip") : "snippet";
        emocon_queue_cmdf(ctx, "PIN\t%s\t%s\t1", kind, es);
    } else if (strcmp(cat, "Trash") == 0) {
        if (drag->is_clip) emocon_queue_cmdf(ctx, "CLIP_DEL\t%s", es);
        else emocon_queue_cmdf(ctx, "DELSNIP\t%s", es);
    } else if (strcmp(cat, "Archive") == 0) {
        emocon_queue_cmdf(ctx, "CLIP_ARCHIVE\t%s", es);
        g_free(es);
        return TRUE;
    } else {
        char *ec = emocon_escape_tsv(!strcmp(cat, "Inbox") ? "General" : cat);
        if (drag->is_clip) {
            emocon_queue_cmdf(ctx, "CLIP_SAVE_SNIP\t%s\t\t%s\t\t1", es, ec);
            g_free(ec);
            g_free(es);
            return TRUE; /* SHEET_SAVED refreshes both chips and cards. */
        } else {
            g_free(ctx->pending_select_val_id);
            ctx->pending_select_val_id = g_strdup(drag->title);
            emocon_queue_cmdf(ctx, "RECAT_SNIP\t%s\t%s", es, ec);
        }
        g_free(ec);
    }
    g_free(es);
    emocon_request_chips(ctx, "snippets");
    emocon_request_view(ctx, true);
    return TRUE;
}

static GtkWidget *make_card_action_icon(
    AppCtx *ctx, const char *kind, const char *val_id,
    const char *tip, const char *extra_cls,
    GtkDrawingAreaDrawFunc draw_fn, gpointer draw_data,
    GCallback click_cb)
{
    GtkWidget *b = emocon_make_vector_btn("emocon-card-icon", 22, 12, draw_fn, draw_data);
    if (extra_cls && *extra_cls) gtk_widget_add_css_class(b, extra_cls);
    gtk_widget_set_tooltip_text(b, tip);
    CardActionData *ad = g_new0(CardActionData, 1);
    ad->ctx = ctx;
    snprintf(ad->kind, sizeof(ad->kind), "%s", kind);
    ad->val_id = g_strdup(val_id ? val_id : "");
    snprintf(ad->tip, sizeof(ad->tip), "%s", tip);
    ad->target_pinned = (GPOINTER_TO_INT(draw_data) == 0);
    g_signal_connect_data(b, "clicked", click_cb, ad, card_action_free, 0);
    GtkEventController *mot = gtk_event_controller_motion_new();
    g_signal_connect(mot, "enter", G_CALLBACK(on_card_icon_enter), ad);
    gtk_widget_add_controller(b, mot);
    return b;
}

static void append_empty_gif_notice(AppCtx *ctx, GtkWidget *dest, GtkWidget *masonry, const char *sec_kind) {
    if (!ctx || !dest) return;
    if (masonry) gtk_box_remove(GTK_BOX(dest), masonry);
    const char *msg = "Drop a GIF here or choose + Add. Your collection works offline.";
    if (sec_kind && strcmp(sec_kind, "gif_trash") == 0) {
        msg = "Trash is empty. Deleted GIFs stay here (up to 25) so you can restore them.";
    } else if (ctx->query[0] != '\0') {
        msg = "No saved GIFs match your search.";
    } else if (strcmp(ctx->active_cat, "Favorites") == 0) {
        msg = "No favorite GIFs yet — pin any GIF with ★.";
    }
    GtkWidget *lbl = gtk_label_new(msg);
    gtk_widget_add_css_class(lbl, "emocon-gif-empty");
    gtk_label_set_wrap(GTK_LABEL(lbl), TRUE);
    gtk_label_set_justify(GTK_LABEL(lbl), GTK_JUSTIFY_CENTER);
    gtk_box_append(GTK_BOX(dest), lbl);
}

static void append_empty_section_notice(AppCtx *ctx, GtkWidget *dest, GtkWidget *grid, const char *sec_kind) {
    if (!ctx || !dest || !sec_kind) return;
    const char *msg = NULL;
    if (strcmp(sec_kind, "snippet") == 0) {
        msg = (!strcmp(ctx->active_cat, "Inbox") || !ctx->active_cat[0]) && !ctx->query[0]
            ? "Inbox is clear. Copied items and unfiled notes appear here. Drag a card to a category to file it."
            : "Save text you type often. Choose + Add to create your first snippet.";
    } else if (strcmp(sec_kind, "pinned_snips") == 0) {
        msg = "No pinned snips or clips yet — star any item or drag it onto Pinned.";
    } else if (strcmp(sec_kind, "archive") == 0 || strcmp(sec_kind, "archive_clip") == 0) {
        msg = "Archive is empty. Older clips move here automatically before expiring.";
    } else if (strcmp(sec_kind, "clip") == 0) {
        msg = ctx->clipboard_enabled
            ? "Copy some text or an image to see it here."
            : "History is off. Enable it in Settings → GIFs & Clips.";
    } else if (strcmp(sec_kind, "trash") == 0) {
        msg = "Trash is empty. Deleted items stay here (up to 25) so you can restore them.";
    }
    if (!msg) return;
    if (grid) gtk_box_remove(GTK_BOX(dest), grid);
    GtkWidget *lbl = gtk_label_new(msg);
    gtk_widget_add_css_class(lbl, "emocon-gif-empty");
    gtk_label_set_wrap(GTK_LABEL(lbl), TRUE);
    gtk_label_set_justify(GTK_LABEL(lbl), GTK_JUSTIFY_CENTER);
    gtk_box_append(GTK_BOX(dest), lbl);
}

typedef struct {
    char *buf;
    char *cursor;
    GtkWidget *recents_target;
    GtkWidget *main_target;
    GtkWidget *cur_grid;
    GtkWidget *cur_masonry;
    GtkWidget *cur_gif_dest;
    GtkWidget *cur_sec_dest;
    GtkWidget *m_cols[8];
    int m_col_h[8];
    int m_ncols;
    int m_col_w;
    int cur_gif_count;
    int cur_sec_items;
    int total_items;
    bool cur_is_gif_sec;
    bool cur_sec_in_main;
    char cur_sec_kind[32];
    int col;
    int row;
    int max_col;
    int cols;
} ViewPumpState;

static void cancel_view_pump(AppCtx *ctx) {
    if (!ctx) return;
    if (ctx->view_pump_id) {
        g_source_remove(ctx->view_pump_id);
        ctx->view_pump_id = 0;
    }
    if (ctx->view_pump) {
        ViewPumpState *st = (ViewPumpState *)ctx->view_pump;
        g_free(st->buf);
        g_free(st);
        ctx->view_pump = NULL;
    }
}

static GtkWidget *section_header(AppCtx *ctx, GtkWidget *dest, const char *title) {
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(hdr, 14);
    gtk_widget_set_margin_end(hdr, 14);
    gtk_widget_set_margin_top(hdr, 12);
    gtk_widget_set_margin_bottom(hdr, 4);
    GtkWidget *lbl = gtk_label_new(title);
    gtk_widget_add_css_class(lbl, "emocon-section");
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
    gtk_widget_set_hexpand(lbl, TRUE);
    gtk_box_append(GTK_BOX(hdr), lbl);
    if (!strcmp(ctx->page, "snippets")) {
        gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
        if (!gtk_widget_get_first_child(dest)) {
            /* The header owns the button. The countdown outlives view rebuilds. */
            GtkWidget *pause = gtk_button_new();
            gtk_widget_add_css_class(pause, "emocon-pause-pill");
            gtk_widget_set_can_focus(pause, FALSE);
            gtk_widget_set_valign(pause, GTK_ALIGN_CENTER);
            g_signal_connect_swapped(pause, "clicked", G_CALLBACK(emocon_toggle_clip_pause), ctx);
            gtk_box_append(GTK_BOX(hdr), pause);
            g_set_weak_pointer(&ctx->clip_pause_btn, pause);
            emocon_update_pause_ui(ctx);
        }
    }
    return hdr;
}

static bool pump_view_lines(AppCtx *ctx, ViewPumpState *st, int max_items, bool append_nav) {
    GtkWidget *recents_target = st->recents_target;
    GtkWidget *main_target = st->main_target;
    GtkWidget *cur_grid = st->cur_grid;
    GtkWidget *cur_masonry = st->cur_masonry;
    GtkWidget *cur_gif_dest = st->cur_gif_dest;
    GtkWidget *cur_sec_dest = st->cur_sec_dest;
    int m_ncols = st->m_ncols;
    int m_col_w = st->m_col_w;
    int cur_gif_count = st->cur_gif_count;
    int cur_sec_items = st->cur_sec_items;
    int total_items = st->total_items;
    bool cur_is_gif_sec = st->cur_is_gif_sec;
    bool cur_sec_in_main = st->cur_sec_in_main;
    int col = st->col, row = st->row, max_col = st->max_col;
    int cols = st->cols > 0 ? st->cols : ctx->emoji_cols;
    int items_done = 0;

    while (st->cursor && *st->cursor) {
        char *line = st->cursor;
        char *nl = strchr(line, '\n');
        if (nl) { *nl = '\0'; st->cursor = nl + 1; }
        else { st->cursor = line + strlen(line); }
        if (line[0] == '\0') continue;

        if (line[0] == 'T' && line[1] == '\t') {
            bool tv = (line[2] == '1');
            gtk_widget_set_visible(ctx->tone_bar, tv && !ctx->in_settings && !ctx->in_shortcuts);
        } else if (line[0] == 'S' && line[1] == '\t') {
            if (cur_grid && max_col > 0 && max_col < cols) {
                for (int c = max_col; c < cols; c++) {
                    GtkWidget *sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
                    gtk_widget_set_hexpand(sp, TRUE);
                    gtk_grid_attach(GTK_GRID(cur_grid), sp, c, 0, 1, 1);
                }
            }
            if (cur_is_gif_sec && cur_gif_count == 0 && strcmp(ctx->page, "gifs") == 0) {
                append_empty_gif_notice(ctx, cur_gif_dest, cur_masonry, st->cur_sec_kind);
            } else if (cur_grid && cur_sec_items == 0 && cur_sec_dest) {
                /* Keep Inbox actions above active clips. Only the last empty
                 * section should announce that the entire Inbox is clear. */
                if (!strcmp(st->cur_sec_kind, "snippet") && (!*ctx->active_cat || !strcmp(ctx->active_cat, "Inbox")) && !ctx->query[0])
                    gtk_box_remove(GTK_BOX(cur_sec_dest), cur_grid);
                else
                    append_empty_section_notice(ctx, cur_sec_dest, cur_grid, st->cur_sec_kind);
            }
            cur_grid = NULL;
            cur_masonry = NULL;
            cur_gif_dest = NULL;
            cur_sec_dest = NULL;
            cur_gif_count = 0;
            cur_sec_items = 0;
            cur_is_gif_sec = false;

            char *p1 = line + 2;
            char *t2 = strchr(p1, '\t');
            if (!t2) continue;
            *t2 = '\0';
            g_autofree char *decoded = !strcmp(ctx->page, "snippets") ? emocon_unescape_tsv(p1) : NULL;
            const char *title = decoded ? decoded : p1;
            char *p2 = t2 + 1;
            int total_count = 0;
            char *t3 = strchr(p2, '\t');
            if (t3) { *t3 = '\0'; total_count = atoi(t3 + 1); }
            const char *skind = p2;
            snprintf(st->cur_sec_kind, sizeof(st->cur_sec_kind), "%s", skind);

            bool is_rec_sec = (strcmp(skind, "recents") == 0 || strcmp(skind, "pinned") == 0);
            GtkWidget *dest = (is_rec_sec && recents_target) ? recents_target : main_target;
            if (!dest) continue;
            cur_sec_in_main = (dest == main_target);

            GtkWidget *hdr = section_header(ctx, dest, title);
            if (strcmp(skind, "recents") == 0 && total_count > 6) {
                char plbl[32];
                if (ctx->recents_expanded) snprintf(plbl, sizeof(plbl), "Less ▴");
                else snprintf(plbl, sizeof(plbl), "More (%d) ▾", total_count);
                GtkWidget *pill = gtk_button_new_with_label(plbl);
                gtk_widget_add_css_class(pill, "emocon-action-pill");
                gtk_widget_set_valign(pill, GTK_ALIGN_CENTER);
                gtk_widget_set_can_focus(pill, FALSE);
                g_signal_connect(pill, "clicked", G_CALLBACK(on_toggle_recents_pill), ctx);
                gtk_box_append(GTK_BOX(hdr), pill);
            } else if (strcmp(ctx->page, "kaomoji") == 0 && strcmp(title, "Recent") == 0 && ctx->query[0] == '\0') {
                GtkWidget *add_pill = gtk_button_new_with_label("+ Add");
                gtk_widget_add_css_class(add_pill, "emocon-action-pill");
                gtk_widget_set_valign(add_pill, GTK_ALIGN_CENTER);
                gtk_widget_set_can_focus(add_pill, FALSE);
                g_signal_connect(add_pill, "clicked", G_CALLBACK(on_add_snippet_pill), ctx);
                gtk_box_append(GTK_BOX(hdr), add_pill);
            } else if ((strcmp(skind, "gif") == 0 || (strcmp(skind, "gif_online") == 0 && !cur_masonry)) && strcmp(ctx->page, "gifs") == 0) {
                if (strcmp(skind, "gif") == 0) {
                    GtkWidget *u_btn = emocon_make_vector_btn("emocon-card-icon", 24, 13, emocon_draw_icon_undo, NULL);
                    gtk_widget_set_tooltip_text(u_btn, "Undo (Ctrl+Z)");
                    g_signal_connect(u_btn, "clicked", G_CALLBACK(on_undo_clicked), ctx);
                    gtk_box_append(GTK_BOX(hdr), u_btn);

                    GtkWidget *r_btn = emocon_make_vector_btn("emocon-card-icon", 24, 13, emocon_draw_icon_redo, NULL);
                    gtk_widget_set_tooltip_text(r_btn, "Redo (Ctrl+Y)");
                    g_signal_connect(r_btn, "clicked", G_CALLBACK(on_redo_clicked), ctx);
                    gtk_box_append(GTK_BOX(hdr), r_btn);
                }

                GtkWidget *add_pill = gtk_button_new_with_label("+ Add");
                gtk_widget_add_css_class(add_pill, "emocon-action-pill");
                gtk_widget_set_valign(add_pill, GTK_ALIGN_CENTER);
                gtk_widget_set_can_focus(add_pill, FALSE);
                g_signal_connect(add_pill, "clicked", G_CALLBACK(on_add_gif_pill), ctx);
                gtk_box_append(GTK_BOX(hdr), add_pill);
            } else if (strcmp(skind, "gif_trash") == 0) {
                GtkWidget *emp_pill = gtk_button_new_with_label("Empty");
                gtk_widget_add_css_class(emp_pill, "emocon-danger-pill");
                gtk_widget_set_valign(emp_pill, GTK_ALIGN_CENTER);
                gtk_widget_set_can_focus(emp_pill, FALSE);
                g_signal_connect(emp_pill, "clicked", G_CALLBACK(on_empty_gif_trash_pill), ctx);
                gtk_box_append(GTK_BOX(hdr), emp_pill);
            } else if (strcmp(skind, "snippet") == 0 && strcmp(ctx->page, "snippets") == 0) {
                GtkWidget *u_btn = emocon_make_vector_btn("emocon-card-icon", 24, 13, emocon_draw_icon_undo, NULL);
                gtk_widget_set_tooltip_text(u_btn, "Undo (Ctrl+Z)");
                g_signal_connect(u_btn, "clicked", G_CALLBACK(on_undo_clicked), ctx);
                gtk_box_append(GTK_BOX(hdr), u_btn);

                GtkWidget *r_btn = emocon_make_vector_btn("emocon-card-icon", 24, 13, emocon_draw_icon_redo, NULL);
                gtk_widget_set_tooltip_text(r_btn, "Redo (Ctrl+Y)");
                g_signal_connect(r_btn, "clicked", G_CALLBACK(on_redo_clicked), ctx);
                gtk_box_append(GTK_BOX(hdr), r_btn);

                GtkWidget *add_pill = gtk_button_new_with_label("+ Add");
                gtk_widget_add_css_class(add_pill, "emocon-action-pill");
                gtk_widget_set_valign(add_pill, GTK_ALIGN_CENTER);
                gtk_widget_set_can_focus(add_pill, FALSE);
                g_signal_connect(add_pill, "clicked", G_CALLBACK(on_add_text_snippet_pill), ctx);
                gtk_box_append(GTK_BOX(hdr), add_pill);
            } else if (strcmp(skind, "clip") == 0 && !ctx->query[0] && strcmp(ctx->active_cat, "Pinned")) {
                GtkWidget *clr_pill = gtk_button_new_with_label("Clear unpinned");
                gtk_widget_add_css_class(clr_pill, "emocon-action-pill");
                gtk_widget_set_tooltip_text(clr_pill, "Clear unpinned clipboard history (pins, Archive and Trash kept)");
                gtk_widget_set_valign(clr_pill, GTK_ALIGN_CENTER);
                gtk_widget_set_can_focus(clr_pill, FALSE);
                g_signal_connect(clr_pill, "clicked", G_CALLBACK(on_clear_clip_pill), ctx);
                gtk_box_append(GTK_BOX(hdr), clr_pill);
            } else if (strcmp(skind, "archive") == 0) {
                GtkWidget *empty = gtk_button_new_with_label("Empty archive");
                gtk_widget_add_css_class(empty, "emocon-danger-pill");
                gtk_widget_set_valign(empty, GTK_ALIGN_CENTER);
                gtk_widget_set_can_focus(empty, FALSE);
                g_signal_connect(empty, "clicked", G_CALLBACK(on_empty_archive_pill), ctx);
                gtk_box_append(GTK_BOX(hdr), empty);
            } else if (strcmp(skind, "trash") == 0) {
                GtkWidget *emp_pill = gtk_button_new_with_label("Empty");
                gtk_widget_add_css_class(emp_pill, "emocon-danger-pill");
                gtk_widget_set_valign(emp_pill, GTK_ALIGN_CENTER);
                gtk_widget_set_can_focus(emp_pill, FALSE);
                g_signal_connect(emp_pill, "clicked", G_CALLBACK(on_empty_trash_pill), ctx);
                gtk_box_append(GTK_BOX(hdr), emp_pill);
            }
            gtk_box_append(GTK_BOX(dest), hdr);
            if (strcmp(skind, "clip") == 0 && ctx->clipboard_enabled && !ctx->clipboard_notice_seen) {
                GtkWidget *ncard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
                gtk_widget_add_css_class(ncard, "emocon-settings-card");
                gtk_widget_set_margin_start(ncard, 14);
                gtk_widget_set_margin_end(ncard, 14);
                gtk_widget_set_margin_bottom(ncard, 6);
                GtkWidget *nlbl = gtk_label_new("Clipboard history is on. Copies are stored locally while Emocon runs.");
                gtk_widget_add_css_class(nlbl, "emocon-setting-desc");
                gtk_label_set_xalign(GTK_LABEL(nlbl), 0.0f);
                gtk_label_set_wrap(GTK_LABEL(nlbl), TRUE);
                gtk_box_append(GTK_BOX(ncard), nlbl);
                GtkWidget *nrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
                GtkWidget *bok = gtk_button_new_with_label("Got it");
                gtk_widget_add_css_class(bok, "emocon-action-pill");
                gtk_widget_set_can_focus(bok, FALSE);
                g_signal_connect(bok, "clicked", G_CALLBACK(on_clip_notice_dismiss), ctx);
                GtkWidget *boff = gtk_button_new_with_label("Turn off");
                gtk_widget_add_css_class(boff, "emocon-action-pill");
                gtk_widget_set_can_focus(boff, FALSE);
                g_signal_connect(boff, "clicked", G_CALLBACK(on_clip_notice_turn_off), ctx);
                GtkWidget *bmng = gtk_button_new_with_label("Manage");
                gtk_widget_add_css_class(bmng, "emocon-action-pill");
                gtk_widget_set_can_focus(bmng, FALSE);
                g_signal_connect(bmng, "clicked", G_CALLBACK(on_clip_notice_manage), ctx);
                gtk_box_append(GTK_BOX(nrow), bok);
                gtk_box_append(GTK_BOX(nrow), boff);
                gtk_box_append(GTK_BOX(nrow), bmng);
                gtk_box_append(GTK_BOX(ncard), nrow);
                gtk_box_append(GTK_BOX(dest), ncard);
            }
            if (main_target && ctx->section_widgets && cur_sec_in_main) {
                g_hash_table_insert(ctx->section_widgets, g_strdup(title), hdr);
            }

            if (strcmp(skind, "gif_online") == 0) {
                ctx->gif_online_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
                GtkWidget *loading = gtk_label_new(ctx->query[0] ? "Searching online GIFs…" : "Loading online GIFs…");
                gtk_widget_add_css_class(loading, "emocon-gif-empty");
                gtk_box_append(GTK_BOX(ctx->gif_online_box), loading);
                gtk_box_append(GTK_BOX(dest), ctx->gif_online_box);
                emocon_gif_schedule_online_query(ctx, ctx->query);
                continue;
            }
            if (strcmp(skind, "gif") == 0 || strcmp(skind, "gif_trash") == 0) {
                m_ncols = ctx->gif_cols >= 2 ? ctx->gif_cols : 2;
                if (m_ncols > 8) m_ncols = 8;
                m_col_w = (ctx->panel_w - 28 - (m_ncols - 1) * 6) / m_ncols;
                if (m_col_w < 100) m_col_w = 150;
                cur_masonry = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
                gtk_box_set_homogeneous(GTK_BOX(cur_masonry), TRUE);
                gtk_widget_set_margin_start(cur_masonry, 14);
                gtk_widget_set_margin_end(cur_masonry, 14);
                gtk_widget_set_margin_top(cur_masonry, 2);
                for (int i = 0; i < m_ncols; i++) {
                    st->m_cols[i] = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
                    st->m_col_h[i] = 0;
                    gtk_box_append(GTK_BOX(cur_masonry), st->m_cols[i]);
                }
                gtk_box_append(GTK_BOX(dest), cur_masonry);
                cur_gif_dest = dest;
                cur_is_gif_sec = (strcmp(skind, "gif") == 0 || strcmp(skind, "gif_trash") == 0);
                continue;
            }

            cur_sec_dest = dest;
            cur_grid = gtk_grid_new();
            gtk_grid_set_column_homogeneous(GTK_GRID(cur_grid), TRUE);
            gtk_grid_set_row_homogeneous(GTK_GRID(cur_grid), TRUE);
            gtk_widget_set_margin_start(cur_grid, 14);
            gtk_widget_set_margin_end(cur_grid, 14);
            gtk_widget_set_margin_top(cur_grid, 2);
            if (strcmp(skind, "snippet") == 0 || strcmp(skind, "clip") == 0 || strcmp(skind, "trash") == 0
                || strcmp(skind, "pinned_snips") == 0 || strcmp(skind, "archive") == 0 || strcmp(skind, "archive_clip") == 0) {
                cols = 1;
                gtk_grid_set_row_homogeneous(GTK_GRID(cur_grid), FALSE);
                gtk_grid_set_column_spacing(GTK_GRID(cur_grid), 0);
                gtk_grid_set_row_spacing(GTK_GRID(cur_grid), 6);
            } else if (strcmp(skind, "kaomoji") == 0) {
                cols = ctx->kao_cols;
                gtk_grid_set_column_spacing(GTK_GRID(cur_grid), 6);
                gtk_grid_set_row_spacing(GTK_GRID(cur_grid), 6);
            } else if (is_rec_sec || strcmp(skind, "mixed") == 0) {
                cols = ctx->emoji_cols;
                gtk_grid_set_column_spacing(GTK_GRID(cur_grid), 6);
                gtk_grid_set_row_spacing(GTK_GRID(cur_grid), 6);
                gtk_widget_add_css_class(cur_grid, "emocon-recent-grid");
            } else if (strcmp(skind, "symbol") == 0) {
                cols = ctx->sym_cols;
                gtk_grid_set_column_spacing(GTK_GRID(cur_grid), 6);
                gtk_grid_set_row_spacing(GTK_GRID(cur_grid), 6);
            } else {
                cols = ctx->emoji_cols;
                gtk_grid_set_column_spacing(GTK_GRID(cur_grid), 4);
                gtk_grid_set_row_spacing(GTK_GRID(cur_grid), 4);
                gtk_widget_add_css_class(cur_grid, "emocon-grid");
            }
            gtk_box_append(GTK_BOX(dest), cur_grid);
            col = 0; row = 0; max_col = 0;
        } else if (line[0] == 'I' && line[1] == '\t' && (cur_grid || cur_masonry)) {
            char *f[6];
            char *p = line + 2;
            int fi = 0;
            while (fi < 6 && p) {
                f[fi++] = p;
                char *tab = strchr(p, '\t');
                if (tab) { *tab = '\0'; p = tab + 1; }
                else p = NULL;
            }
            if (fi < 5) continue;
            const char *kind = f[0];
            char *val_id = emocon_unescape_tsv(f[1]);
            char *chars = emocon_unescape_tsv(f[2]);
            char *hover = emocon_unescape_tsv(f[3]);
            int span = atoi(f[4]);
            bool item_flag = (fi >= 6 && f[5][0] == '1');

            if (cur_masonry && (strcmp(kind, "gif") == 0 || strcmp(kind, "trash_gif") == 0)) {
                bool is_trash = (strcmp(kind, "trash_gif") == 0);
                int img_w = 160, img_h = 100;
                const char *gif_footer = hover;
                const char *u1 = hover ? strchr(hover, '\x1F') : NULL;
                if (u1) {
                    int vw = atoi(hover);
                    if (vw > 0) img_w = vw;
                    const char *u2 = strchr(u1 + 1, '\x1F');
                    if (u2) {
                        int vh = atoi(u1 + 1);
                        if (vh > 0) img_h = vh;
                        gif_footer = u2 + 1;
                    }
                }
                int best_c = 0;
                for (int i = 1; i < m_ncols; i++) {
                    if (st->m_col_h[i] < st->m_col_h[best_c]) best_c = i;
                }
                int th = (int)emocon_blood_gif_tile_h((uint64_t)m_col_w, (uint64_t)img_w, (uint64_t)img_h);

                GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
                gtk_widget_add_css_class(card, "emocon-gif-card");
                gtk_widget_set_hexpand(card, TRUE);
                gtk_widget_set_overflow(card, GTK_OVERFLOW_HIDDEN);

                GtkWidget *ov = gtk_overlay_new();
                GtkWidget *body_btn = gtk_button_new();
                gtk_widget_add_css_class(body_btn, "emocon-card-body");
                gtk_widget_set_can_focus(body_btn, FALSE);
                gtk_widget_set_hexpand(body_btn, TRUE);
                GtkWidget *pic = emocon_gif_create_picture(ctx, card, chars, th, img_w, img_h);
                gtk_button_set_child(GTK_BUTTON(body_btn), pic);

                CellData *cd = cell_data_new(ctx, kind, val_id, chars, gif_footer);
                g_object_set_data(G_OBJECT(card), "cell_data", cd);
                g_signal_connect_data(body_btn, "clicked", G_CALLBACK(on_cell_clicked), cd, cell_data_free, 0);
                if (!is_trash) {
                    emocon_gif_attach_drag_source(body_btn, chars);
                }
                gtk_overlay_set_child(GTK_OVERLAY(ov), body_btn);

                GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
                gtk_widget_add_css_class(bar, "emocon-gif-actions");
                if (is_trash) gtk_widget_add_css_class(bar, "always-show");
                gtk_widget_set_halign(bar, GTK_ALIGN_END);
                gtk_widget_set_valign(bar, GTK_ALIGN_START);

                if (is_trash) {
                    gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                        ctx, kind, val_id,
                        "Restore GIF",
                        NULL,
                        emocon_draw_icon_undo, NULL,
                        G_CALLBACK(on_card_restore_clicked)));
                    gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                        ctx, kind, val_id,
                        "Delete forever",
                        "danger",
                        emocon_draw_icon_trash, NULL,
                        G_CALLBACK(on_card_del_clicked)));
                } else {
                    gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                        ctx, kind, val_id,
                        item_flag ? "Unpin GIF" : "Pin to Favorites",
                        item_flag ? "pinned" : NULL,
                        emocon_draw_icon_pin, GINT_TO_POINTER(item_flag ? 1 : 0),
                        G_CALLBACK(on_card_pin_clicked)));
                    gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                        ctx, kind, val_id,
                        "Move GIF to Trash",
                        "danger",
                        emocon_draw_icon_trash, NULL,
                        G_CALLBACK(on_card_del_clicked)));
                }
                gtk_overlay_add_overlay(GTK_OVERLAY(ov), bar);
                gtk_box_append(GTK_BOX(card), ov);
                gtk_box_append(GTK_BOX(st->m_cols[best_c]), card);
                st->m_col_h[best_c] += th + 8;
                cur_gif_count++;
                total_items++;
                if (append_nav && ctx->nav_cells) {
                    g_ptr_array_add(ctx->nav_cells, card);
                }
                g_free(val_id); g_free(chars); g_free(hover);
                continue;
            }
            if (!cur_grid) {
                g_free(val_id); g_free(chars); g_free(hover);
                continue;
            }
            bool is_mixed = (strcmp(st->cur_sec_kind, "recents") == 0 || strcmp(st->cur_sec_kind, "pinned") == 0 || strcmp(st->cur_sec_kind, "mixed") == 0);
            if (!is_mixed) span = 1;
            if (span > cols) span = cols;
            if (col + span > cols) { row++; col = 0; }

            int base_sz = (strcmp(ctx->density, "compact") == 0) ? 38 : (strcmp(ctx->density, "large") == 0 ? 54 : 46);
            GtkWidget *btn = NULL;
            if ((strcmp(kind, "clip") == 0 || strcmp(kind, "clip_img") == 0
                 || strcmp(kind, "archive_clip") == 0 || strcmp(kind, "archive_clip_img") == 0
                 || strcmp(kind, "snippet") == 0 || strcmp(kind, "snippet_img") == 0
                 || strcmp(kind, "trash_snip") == 0 || strcmp(kind, "trash_snip_img") == 0
                 || strcmp(kind, "trash_clip") == 0 || strcmp(kind, "trash_clip_img") == 0) && !is_mixed) {
                bool is_trash = (strncmp(kind, "trash_", 6) == 0);
                bool is_archive = g_str_has_prefix(kind, "archive_clip");
                bool is_img = g_str_has_suffix(kind, "_img");
                bool is_clip = is_archive || g_str_has_prefix(kind, "clip") || g_str_has_prefix(kind, "trash_clip");
                const char *item_meta = hover;
                GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
                gtk_widget_add_css_class(card, "emocon-snippet-card");
                gtk_widget_set_hexpand(card, TRUE);

                GtkWidget *body_btn = gtk_button_new();
                gtk_widget_add_css_class(body_btn, "emocon-card-body");
                gtk_widget_set_can_focus(body_btn, FALSE);
                gtk_widget_set_hexpand(body_btn, TRUE);

                if (is_img && !is_clip) {
                    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
                    GtkWidget *trow_s = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
                    GtkWidget *tl = gtk_label_new(val_id);
                    gtk_widget_add_css_class(tl, "emocon-snippet-title");
                    gtk_label_set_xalign(GTK_LABEL(tl), 0.0f);
                    gtk_widget_set_hexpand(tl, TRUE);
                    gtk_label_set_ellipsize(GTK_LABEL(tl), PANGO_ELLIPSIZE_END);
                    gtk_box_append(GTK_BOX(trow_s), tl);
                    gtk_box_append(GTK_BOX(vbox), trow_s);
                    GdkTexture *ttex = get_scaled_thumb_texture(ctx, chars, 360, 160);
                    GtkWidget *pic = ttex ? gtk_picture_new_for_paintable(GDK_PAINTABLE(ttex)) : gtk_picture_new_for_filename(chars);
                    if (ttex) g_object_unref(ttex);
                    gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_CONTAIN);
                    gtk_widget_add_css_class(pic, "emocon-clip-thumb");
                    gtk_widget_set_size_request(pic, -1, 76);
                    gtk_widget_set_hexpand(pic, TRUE);
                    gtk_box_append(GTK_BOX(vbox), pic);
                    gtk_button_set_child(GTK_BUTTON(body_btn), vbox);
                } else if (is_img) {
                    GdkTexture *ttex = get_scaled_thumb_texture(ctx, chars, 360, 180);
                    GtkWidget *pic = ttex ? gtk_picture_new_for_paintable(GDK_PAINTABLE(ttex)) : gtk_picture_new_for_filename(chars);
                    if (ttex) g_object_unref(ttex);
                    gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_CONTAIN);
                    gtk_widget_add_css_class(pic, "emocon-clip-thumb");
                    gtk_widget_set_size_request(pic, -1, 84);
                    gtk_widget_set_hexpand(pic, TRUE);
                    gtk_button_set_child(GTK_BUTTON(body_btn), pic);
                } else if (is_clip) {
                    GtkWidget *pl = gtk_label_new(chars);
                    gtk_widget_add_css_class(pl, "emocon-snippet-preview");
                    gtk_label_set_xalign(GTK_LABEL(pl), 0.0f);
                    gtk_widget_set_hexpand(pl, TRUE);
                    gtk_label_set_ellipsize(GTK_LABEL(pl), PANGO_ELLIPSIZE_END);
                    gtk_label_set_lines(GTK_LABEL(pl), 2);
                    gtk_label_set_wrap(GTK_LABEL(pl), TRUE);
                    gtk_button_set_child(GTK_BUTTON(body_btn), pl);
                } else {
                    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
                    GtkWidget *trow_s = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
                    GtkWidget *tl = gtk_label_new(val_id);
                    gtk_widget_add_css_class(tl, "emocon-snippet-title");
                    gtk_label_set_xalign(GTK_LABEL(tl), 0.0f);
                    gtk_widget_set_hexpand(tl, TRUE);
                    gtk_label_set_ellipsize(GTK_LABEL(tl), PANGO_ELLIPSIZE_END);
                    gtk_box_append(GTK_BOX(trow_s), tl);
                    gtk_box_append(GTK_BOX(vbox), trow_s);

                    char preview[128];
                    size_t pi = 0;
                    for (const char *cp = chars; *cp && pi < sizeof(preview) - 1; cp++) {
                        preview[pi++] = ((unsigned char)*cp < 32) ? ' ' : *cp;
                    }
                    preview[pi] = '\0';
                    emocon_utf8_truncate(preview, sizeof(preview) - 1);
                    GtkWidget *pl = gtk_label_new(preview);
                    gtk_widget_add_css_class(pl, "emocon-snippet-preview");
                    gtk_label_set_xalign(GTK_LABEL(pl), 0.0f);
                    gtk_label_set_ellipsize(GTK_LABEL(pl), PANGO_ELLIPSIZE_END);
                    gtk_box_append(GTK_BOX(vbox), pl);
                    gtk_button_set_child(GTK_BUTTON(body_btn), vbox);
                }

                CellData *cd = cell_data_new(ctx, kind, val_id, chars, hover);
                g_object_set_data(G_OBJECT(card), "cell_data", cd);
                g_signal_connect_data(body_btn, "clicked", G_CALLBACK(on_cell_clicked), cd, cell_data_free, 0);
                gtk_box_append(GTK_BOX(card), body_btn);

                /* Compact footer bar under card: optional 6-dot drag grip + size/dims on left, vector action icons on right */
                GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
                gtk_widget_add_css_class(bar, "emocon-card-bar");

                if (!is_trash && !is_archive && strcmp(ctx->page, "snippets") == 0) {
                    GtkWidget *grip = gtk_drawing_area_new();
                    gtk_widget_add_css_class(grip, "emocon-drag-grip");
                    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(grip), 16);
                    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(grip), 18);
                    gtk_widget_set_valign(grip, GTK_ALIGN_CENTER);
                    gtk_widget_set_cursor_from_name(grip, "grab");
                    gtk_widget_set_tooltip_text(grip, is_clip ? "Drag onto a Snips tab" : "Drag to reorder or drop onto a tab");
                    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(grip), emocon_draw_icon_grip, NULL, NULL);

                    GtkDragSource *ds = gtk_drag_source_new();
                    gtk_drag_source_set_actions(ds, GDK_ACTION_MOVE);
                    EmoconSnipDrag *dp = g_new0(EmoconSnipDrag, 1);
                    dp->ctx = ctx;
                    dp->is_clip = is_clip;
                    dp->is_image = is_img;
                    dp->title = g_strdup(val_id);
                    g_signal_connect_data(ds, "prepare", G_CALLBACK(on_snip_drag_prepare), dp, snip_drag_payload_free, 0);
                    g_signal_connect_object(ds, "drag-begin", G_CALLBACK(on_snip_drag_begin), card, 0);
                    g_signal_connect_object(ds, "drag-end", G_CALLBACK(on_snip_drag_end), card, 0);
                    gtk_widget_add_controller(grip, GTK_EVENT_CONTROLLER(ds));
                    gtk_box_append(GTK_BOX(bar), grip);
                }
                if (!is_clip && !is_trash && strcmp(ctx->page, "snippets") == 0 && ctx->query[0] == '\0') {
                    GtkDropTarget *dt = gtk_drop_target_new(emocon_snip_drag_get_type(), GDK_ACTION_MOVE);
                    gtk_drop_target_set_preload(dt, TRUE);
                    g_object_set_data_full(G_OBJECT(dt), "dst-title", g_strdup(val_id), g_free);
                    g_signal_connect(dt, "motion", G_CALLBACK(on_snip_drop_motion), ctx);
                    g_signal_connect(dt, "leave", G_CALLBACK(on_snip_drop_leave), ctx);
                    g_signal_connect(dt, "drop", G_CALLBACK(on_snip_drop_accept), ctx);
                    gtk_widget_add_controller(card, GTK_EVENT_CONTROLLER(dt));
                }

                GtkWidget *ml = gtk_label_new(item_meta);
                gtk_label_set_ellipsize(GTK_LABEL(ml), PANGO_ELLIPSIZE_END);
                gtk_widget_add_css_class(ml, "emocon-card-meta");
                gtk_label_set_xalign(GTK_LABEL(ml), 0.0f);
                gtk_widget_set_hexpand(ml, TRUE);
                gtk_box_append(GTK_BOX(bar), ml);

                if (is_trash) {
                    gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                        ctx, kind, val_id,
                        "Restore",
                        NULL,
                        emocon_draw_icon_undo, NULL,
                        G_CALLBACK(on_card_restore_clicked)));
                    gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                        ctx, kind, val_id,
                        "Delete forever",
                        "danger",
                        emocon_draw_icon_trash, NULL,
                        G_CALLBACK(on_card_del_clicked)));
                } else {
                    GtkWidget *preview_btn = make_card_action_icon(
                        ctx, kind, val_id, "Quick Look (Space)", NULL,
                        emocon_draw_card_eye, NULL, G_CALLBACK(on_card_preview_clicked));
                    if (is_img) g_object_set_data_full(G_OBJECT(preview_btn), "preview-image", g_strdup(chars), g_free);
                    gtk_box_append(GTK_BOX(bar), preview_btn);
                    if (is_archive) {
                        gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                            ctx, kind, val_id, "Restore to Clipboard", NULL,
                            emocon_draw_card_restore, NULL, G_CALLBACK(on_card_restore_clicked)));
                    } else {
                        if (!is_img) {
                            gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                                ctx, kind, val_id, is_clip ? "Open as Note" : "Edit in Editor", NULL,
                                emocon_draw_card_note, NULL, G_CALLBACK(on_card_edit_clicked)));
                        }
                        if (is_clip) {
                            gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                                ctx, kind, val_id, "Archive", NULL,
                                emocon_draw_card_archive, NULL, G_CALLBACK(on_card_archive_clicked)));
                        }
                        gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                            ctx, kind, val_id, item_flag ? "Unpin" : "Pin", item_flag ? "pinned" : NULL,
                            emocon_draw_icon_pin, GINT_TO_POINTER(item_flag), G_CALLBACK(on_card_pin_clicked)));
                    }
                    gtk_box_append(GTK_BOX(bar), make_card_action_icon(
                        ctx, kind, val_id,
                        "Move to Trash",
                        "danger",
                        emocon_draw_icon_trash, NULL,
                        G_CALLBACK(on_card_del_clicked)));
                }

                gtk_box_append(GTK_BOX(card), bar);
                g_free(val_id); g_free(chars); g_free(hover);
                gtk_grid_attach(GTK_GRID(cur_grid), card, col, row, span, 1);
                if (append_nav && ctx->nav_cells) {
                    g_ptr_array_add(ctx->nav_cells, card);
                }
                col += span;
                if (col > max_col) max_col = col;
                cur_sec_items++;
                total_items++;
                continue;
            } else if (strcmp(kind, "snippet") == 0 || strcmp(kind, "snippet_img") == 0) {
                btn = gtk_button_new();
                gtk_widget_add_css_class(btn, "emocon-snippet-card");
                if (is_mixed) gtk_widget_add_css_class(btn, "emocon-recent-tile");
                GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
                GtkWidget *tl = gtk_label_new(val_id);
                gtk_widget_add_css_class(tl, "emocon-snippet-title");
                gtk_label_set_xalign(GTK_LABEL(tl), 0.0f);
                gtk_label_set_ellipsize(GTK_LABEL(tl), PANGO_ELLIPSIZE_END);
                gtk_box_append(GTK_BOX(vbox), tl);
                gtk_button_set_child(GTK_BUTTON(btn), vbox);
                gtk_widget_set_size_request(btn, -1, 44);
            } else {
                btn = gtk_button_new_with_label(chars);
                if (strcmp(kind, "emoji") == 0) {
                    gtk_widget_add_css_class(btn, "emocon-cell");
                    if (is_mixed) {
                        gtk_widget_add_css_class(btn, "emocon-recent-emoji");
                        gtk_widget_add_css_class(btn, "emocon-recent-tile");
                        gtk_widget_set_size_request(btn, base_sz, base_sz - 2);
                    } else {
                        gtk_widget_set_size_request(btn, base_sz, base_sz);
                    }
                } else if (strcmp(kind, "symbol") == 0) {
                    gtk_widget_add_css_class(btn, "emocon-symcell");
                    if (is_mixed) gtk_widget_add_css_class(btn, "emocon-recent-tile");
                    gtk_widget_set_size_request(btn, base_sz, base_sz - 2);
                } else {
                    gtk_widget_add_css_class(btn, "emocon-kaocell");
                    if (is_mixed) {
                        gtk_widget_add_css_class(btn, "emocon-recent-kao");
                        gtk_widget_add_css_class(btn, "emocon-recent-tile");
                    }
                    gtk_widget_set_size_request(btn, span * base_sz, is_mixed ? (base_sz - 2) : (base_sz - 8));
                }
                GtkWidget *lbl = gtk_button_get_child(GTK_BUTTON(btn));
                if (GTK_IS_LABEL(lbl)) {
                    gtk_label_set_xalign(GTK_LABEL(lbl), 0.5f);
                    gtk_widget_set_valign(lbl, GTK_ALIGN_CENTER);
                    if (strcmp(kind, "kaomoji") == 0) {
                        gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
                        gtk_label_set_max_width_chars(GTK_LABEL(lbl), 1);
                    }
                }
            }
            gtk_widget_set_can_focus(btn, FALSE);
            gtk_widget_set_hexpand(btn, TRUE);

            CellData *cd = cell_data_new(ctx, kind, val_id, chars, hover);
            g_free(val_id); g_free(chars); g_free(hover);
            g_object_set_data(G_OBJECT(btn), "cell_data", cd);
            g_signal_connect_data(btn, "clicked", G_CALLBACK(on_cell_clicked), cd, cell_data_free, 0);
            if (append_nav && ctx->nav_cells) {
                g_ptr_array_add(ctx->nav_cells, btn);
            }

            gtk_grid_attach(GTK_GRID(cur_grid), btn, col, row, span, 1);
            col += span;
            if (col > max_col) max_col = col;
            cur_sec_items++;
            total_items++;
            if (cur_sec_in_main) items_done++;
            if (max_items > 0 && items_done >= max_items && cur_sec_in_main && !cur_is_gif_sec && st->cursor && *st->cursor) {
                st->cur_grid = cur_grid;
                st->cur_masonry = cur_masonry;
                st->cur_gif_dest = cur_gif_dest;
                st->cur_sec_dest = cur_sec_dest;
                st->m_ncols = m_ncols;
                st->m_col_w = m_col_w;
                st->cur_gif_count = cur_gif_count;
                st->cur_sec_items = cur_sec_items;
                st->total_items = total_items;
                st->cur_is_gif_sec = cur_is_gif_sec;
                st->cur_sec_in_main = cur_sec_in_main;
                st->col = col;
                st->row = row;
                st->max_col = max_col;
                st->cols = cols;
                return false;
            }
        }
    }
    if (cur_grid && max_col > 0 && max_col < cols) {
        for (int c = max_col; c < cols; c++) {
            GtkWidget *sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
            gtk_widget_set_hexpand(sp, TRUE);
            gtk_grid_attach(GTK_GRID(cur_grid), sp, c, 0, 1, 1);
        }
    }
    if (cur_is_gif_sec && cur_gif_count == 0 && strcmp(ctx->page, "gifs") == 0) {
        append_empty_gif_notice(ctx, cur_gif_dest, cur_masonry, st->cur_sec_kind);
    } else if (cur_grid && cur_sec_items == 0 && cur_sec_dest) {
        append_empty_section_notice(ctx, cur_sec_dest, cur_grid, st->cur_sec_kind);
    } else if (main_target && ctx->query[0] != '\0' && total_items == 0 && !ctx->gif_online_box) {
        if (!strcmp(ctx->page, "snippets") && !gtk_widget_get_first_child(main_target))
            gtk_box_append(GTK_BOX(main_target), section_header(ctx, main_target, "Snips"));
        GtkWidget *nlbl = gtk_label_new("No matches. Try a shorter word or clear your filters.");
        gtk_widget_add_css_class(nlbl, "emocon-gif-empty");
        gtk_label_set_wrap(GTK_LABEL(nlbl), TRUE);
        gtk_label_set_justify(GTK_LABEL(nlbl), GTK_JUSTIFY_CENTER);
        gtk_box_append(GTK_BOX(main_target), nlbl);
    }
    st->total_items = total_items;
    return true;
}

static gboolean on_view_pump_idle(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->running || !ctx->view_pump) {
        if (ctx) ctx->view_pump_id = 0;
        return G_SOURCE_REMOVE;
    }
    ViewPumpState *st = (ViewPumpState *)ctx->view_pump;
    if (pump_view_lines(ctx, st, 96, true)) {
        ctx->view_pump_id = 0;
        g_free(st->buf);
        g_free(st);
        ctx->view_pump = NULL;
        if (ctx->gif_slots && ctx->gif_slots->len > 0) {
            emocon_gif_sync_playback(ctx);
        }
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void flush_view_pump(AppCtx *ctx) {
    if (!ctx || !ctx->view_pump) return;
    if (ctx->view_pump_id) {
        g_source_remove(ctx->view_pump_id);
        ctx->view_pump_id = 0;
    }
    ViewPumpState *st = (ViewPumpState *)ctx->view_pump;
    pump_view_lines(ctx, st, 0, true);
    g_free(st->buf);
    g_free(st);
    ctx->view_pump = NULL;
}

/* ---- Scroll preservation helpers ---- */

typedef struct { AppCtx *ctx; GtkAdjustment *adj; double val; bool follow_sel; bool is_timer; } ScrollRestore;

static void scroll_restore_free(gpointer data) {
    ScrollRestore *sr = (ScrollRestore *)data;
    if (!sr) return;
    if (sr->adj) g_object_unref(sr->adj);
    g_free(sr);
}

static gboolean restore_scroll_idle(gpointer data) {
    ScrollRestore *sr = (ScrollRestore *)data;
    if (sr->ctx) {
        if (sr->is_timer) sr->ctx->scroll_restore_timer_id = 0;
        else sr->ctx->scroll_restore_idle_id = 0;
    }
    if (sr->ctx && sr->ctx->running && sr->adj) {
        if (sr->val > 0.0) {
            double max_v = fmax(0.0, gtk_adjustment_get_upper(sr->adj) - gtk_adjustment_get_page_size(sr->adj));
            gtk_adjustment_set_value(sr->adj, fmin(sr->val, max_v));
        }
        if (sr->follow_sel && sr->ctx->nav_cells && sr->ctx->sel_idx >= 0
            && sr->ctx->sel_idx < (int)sr->ctx->nav_cells->len) {
            scroll_nav_cell_into_view(sr->ctx, g_ptr_array_index(sr->ctx->nav_cells, sr->ctx->sel_idx));
        }
    }
    return G_SOURCE_REMOVE;
}

static void cancel_scroll_restore(AppCtx *ctx) {
    if (!ctx) return;
    if (ctx->scroll_restore_idle_id) {
        g_source_remove(ctx->scroll_restore_idle_id);
        ctx->scroll_restore_idle_id = 0;
    }
    if (ctx->scroll_restore_timer_id) {
        g_source_remove(ctx->scroll_restore_timer_id);
        ctx->scroll_restore_timer_id = 0;
    }
}

typedef struct { AppCtx *ctx; double old_val; int old_recents_h; } RecentsScrollFix;

static gboolean fix_recents_scroll_cb(gpointer data) {
    RecentsScrollFix *fix = (RecentsScrollFix *)data;
    if (!fix->ctx || !fix->ctx->running) {
        g_free(fix);
        return G_SOURCE_REMOVE;
    }
    gtk_widget_set_size_request(fix->ctx->recents_box, -1, -1);
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(fix->ctx->scroll));
    if (adj && fix->old_val > 0.0) {
        int new_h = gtk_widget_get_height(fix->ctx->recents_box);
        int delta = (fix->old_recents_h > 0 && new_h > 0) ? (new_h - fix->old_recents_h) : 0;
        double target = fix->old_val + (double)delta;
        double max_v = fmax(0.0, gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj));
        if (target < 0.0) target = 0.0;
        if (target > max_v) target = max_v;
        gtk_adjustment_set_value(adj, target);
    }
    g_free(fix);
    return G_SOURCE_REMOVE;
}

static void collect_nav_cells_rec(GtkWidget *w, GPtrArray *out) {
    if (!w) return;
    if (g_object_get_data(G_OBJECT(w), "cell_data")) {
        g_ptr_array_add(out, w);
        return;
    }
    for (GtkWidget *c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c)) {
        collect_nav_cells_rec(c, out);
    }
}

void emocon_rebuild_nav_cells(AppCtx *ctx, int preferred_idx) {
    if (!ctx || !ctx->nav_cells) return;
    emocon_clear_nav_cells(ctx);
    if (ctx->recents_box && gtk_widget_get_visible(ctx->recents_box)) {
        collect_nav_cells_rec(ctx->recents_box, ctx->nav_cells);
    }
    collect_nav_cells_rec(ctx->main_box, ctx->nav_cells);
    if (ctx->nav_cells->len > 0) {
        int idx = preferred_idx;
        if (idx < 0) idx = 0;
        if (idx >= (int)ctx->nav_cells->len) idx = (int)ctx->nav_cells->len - 1;
        emocon_select_nav_cell(ctx, idx, false);
    }
}

static int find_vertical_neighbor(AppCtx *ctx, int cur_idx, int dir) {
    if (!ctx || !ctx->nav_cells || cur_idx < 0 || cur_idx >= (int)ctx->nav_cells->len) return cur_idx;
    GtkWidget *cur = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, cur_idx));
    graphene_point_t cpt;
    if (!gtk_widget_compute_point(cur, ctx->content_box, &GRAPHENE_POINT_INIT(0.0f, 0.0f), &cpt)) {
        return cur_idx + dir;
    }
    double cx = (double)cpt.x + (double)gtk_widget_get_width(cur) * 0.5;
    double cy = (double)cpt.y + (double)gtk_widget_get_height(cur) * 0.5;
    int best_idx = cur_idx;
    double best_dy = 1e9;
    double best_dx = 1e9;
    int n = (int)ctx->nav_cells->len;
    for (int i = 0; i < n; i++) {
        if (i == cur_idx) continue;
        GtkWidget *w = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, i));
        graphene_point_t pt;
        if (!gtk_widget_compute_point(w, ctx->content_box, &GRAPHENE_POINT_INIT(0.0f, 0.0f), &pt)) continue;
        double wy = (double)pt.y + (double)gtk_widget_get_height(w) * 0.5;
        double dy = (wy - cy) * (double)dir;
        if (dy < 14.0) continue; /* same row or wrong direction */
        double wx = (double)pt.x + (double)gtk_widget_get_width(w) * 0.5;
        double dx = fabs(wx - cx);
        /* Pick the closest row first (within 18px vertical tolerance), then closest column */
        if (dy + 18.0 < best_dy || (fabs(dy - best_dy) <= 18.0 && dx < best_dx)) {
            best_dy = dy;
            best_dx = dx;
            best_idx = i;
        }
    }
    return best_idx;
}

static void apply_recents_buf(AppCtx *ctx, char *buf) {
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
    double old_v = adj ? gtk_adjustment_get_value(adj) : 0.0;
    int old_h = gtk_widget_get_height(ctx->recents_box);
    int prev_sel = ctx->sel_idx;
    emocon_clear_nav_cells(ctx);
    if (old_h > 0) gtk_widget_set_size_request(ctx->recents_box, -1, old_h);
    emocon_clear_box(ctx->recents_box);
    ViewPumpState rst = {0};
    rst.cursor = buf;
    rst.recents_target = ctx->recents_box;
    rst.cols = ctx->emoji_cols;
    pump_view_lines(ctx, &rst, 0, false);
    emocon_rebuild_nav_cells(ctx, prev_sel >= 0 ? prev_sel : 0);
    RecentsScrollFix *fix = g_new0(RecentsScrollFix, 1);
    fix->ctx = ctx; fix->old_val = old_v; fix->old_recents_h = old_h;
    g_idle_add(fix_recents_scroll_cb, fix);
}

static gboolean sync_gif_playback_idle(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->gif_sync_idle_id = 0;
    if (ctx->running) emocon_gif_sync_playback(ctx);
    return G_SOURCE_REMOVE;
}

static void schedule_gif_playback_sync(AppCtx *ctx) {
    if (!ctx || !ctx->running) return;
    if (ctx->gif_sync_idle_id) g_source_remove(ctx->gif_sync_idle_id);
    ctx->gif_sync_idle_id = g_idle_add(sync_gif_playback_idle, ctx);
}

static void on_scroll_adj_changed(GtkAdjustment *adj, gpointer data) {
    (void)adj;
    emocon_gif_sync_playback((AppCtx *)data);
}

static void apply_view_buf(AppCtx *ctx, char *buf, bool preserve_scroll) {
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
    double saved_v = (preserve_scroll && adj) ? gtk_adjustment_get_value(adj) : 0.0;
    int prev_sel = preserve_scroll ? ctx->sel_idx : 0;
    cancel_scroll_restore(ctx);
    cancel_view_pump(ctx);
    ctx->view_needs_reload = false;
    emocon_clear_nav_cells(ctx);
    emocon_gif_clear_slots(ctx);
    emocon_gif_reset_online_view(ctx);
    emocon_clear_box(ctx->recents_box);
    emocon_clear_box(ctx->main_box);
    gtk_widget_set_visible(ctx->recents_box, TRUE);
    if (ctx->section_widgets) g_hash_table_remove_all(ctx->section_widgets);

    ViewPumpState st = {0};
    st.cursor = buf;
    st.recents_target = ctx->recents_box;
    st.main_target = ctx->main_box;
    st.cols = ctx->emoji_cols;
    /* Paint first 48 main-grid items immediately (< 5ms, ~1.7x viewport) with direct nav_cells population,
     * then stream remaining off-screen cells in idle slices. */
    bool done = pump_view_lines(ctx, &st, preserve_scroll ? 0 : 48, true);
    bool followed_pending_sel = false;
    if (ctx->nav_cells && ctx->nav_cells->len > 0) {
        int idx = prev_sel >= 0 ? prev_sel : 0;
        if (ctx->pending_select_val_id) {
            for (guint i = 0; i < ctx->nav_cells->len; i++) {
                GtkWidget *cw = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, i));
                CellData *cd = cw ? (CellData *)g_object_get_data(G_OBJECT(cw), "cell_data") : NULL;
                if (cd && (strcmp(cd->kind, "snippet") == 0 || strcmp(cd->kind, "snippet_img") == 0)
                    && strcmp(cd->val_id, ctx->pending_select_val_id) == 0) {
                    idx = (int)i;
                    followed_pending_sel = true;
                    break;
                }
            }
        }
        if (idx >= (int)ctx->nav_cells->len) idx = (int)ctx->nav_cells->len - 1;
        emocon_select_nav_cell(ctx, idx, false);
    }
    g_clear_pointer(&ctx->pending_select_val_id, g_free);
    if (ctx->footer_label) {
        g_autofree char *status = g_object_steal_data(G_OBJECT(ctx->footer_label), "after-refresh");
        if (status) gtk_label_set_text(GTK_LABEL(ctx->footer_label), status);
    }
    if (!done && st.cursor && *st.cursor) {
        ViewPumpState *heap = (ViewPumpState *)g_memdup2(&st, sizeof(st));
        heap->buf = g_strdup(st.cursor);
        heap->cursor = heap->buf;
        ctx->view_pump = heap;
        ctx->view_pump_id = g_idle_add(on_view_pump_idle, ctx);
    }
    if (preserve_scroll && adj && (saved_v > 0.0 || followed_pending_sel)) {
        ScrollRestore *sr1 = g_new0(ScrollRestore, 1);
        sr1->ctx = ctx; sr1->adj = g_object_ref(adj); sr1->val = saved_v; sr1->follow_sel = followed_pending_sel; sr1->is_timer = false;
        ctx->scroll_restore_idle_id = g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, restore_scroll_idle, sr1, scroll_restore_free);
        ScrollRestore *sr2 = g_new0(ScrollRestore, 1);
        sr2->ctx = ctx; sr2->adj = g_object_ref(adj); sr2->val = saved_v; sr2->follow_sel = followed_pending_sel; sr2->is_timer = true;
        ctx->scroll_restore_timer_id = g_timeout_add_full(G_PRIORITY_DEFAULT, 35, restore_scroll_idle, sr2, scroll_restore_free);
    } else if (!preserve_scroll && adj) {
        gtk_adjustment_set_value(adj, 0.0);
    }
    if (ctx->scroll) gtk_widget_queue_draw(ctx->scroll);
    schedule_gif_playback_sync(ctx);

    if (ctx->pending_enter_pick) {
        bool p_shift = ctx->pending_enter_shift;
        bool p_alt = ctx->pending_enter_alt;
        ctx->pending_enter_pick = false;
        ctx->pending_enter_shift = false;
        ctx->pending_enter_alt = false;
        bool sheet_open = ctx->sheet_revealer && gtk_revealer_get_reveal_child(GTK_REVEALER(ctx->sheet_revealer));
        if (!preserve_scroll && ctx->win && gtk_widget_get_visible(ctx->win)
            && !ctx->in_settings && !ctx->in_shortcuts && !sheet_open
            && ctx->nav_cells && ctx->nav_cells->len > 0) {
            GtkWidget *btn = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, 0));
            CellData *cd = btn ? (CellData *)g_object_get_data(G_OBJECT(btn), "cell_data") : NULL;
            if (cd) {
                trigger_cell_pick(btn, cd, true, p_shift, p_alt);
            }
        }
    }
}

/* ---- Chip bar, tabs, categories, search ---- */

/* The selected Snips tab must stay usable even while browsing distant drop
 * targets. Lay out whole buttons between the arrows, reserving the active
 * button's measured width before spending space on its siblings. */
typedef struct {
    GtkWidget parent_instance;
    int page_width;
    int skip;  /* Number of inactive buttons to skip, or -1 for automatic reveal. */
    double wheel;
} SnipsStrip;
typedef GtkWidgetClass SnipsStripClass;
G_DEFINE_TYPE(SnipsStrip, snips_strip, GTK_TYPE_WIDGET)

static void snips_strip_clear(GtkWidget *strip) {
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(strip))) gtk_widget_unparent(child);
    ((SnipsStrip *)strip)->skip = -1;
}

static void snips_strip_dispose(GObject *obj) {
    snips_strip_clear(GTK_WIDGET(obj));
    G_OBJECT_CLASS(snips_strip_parent_class)->dispose(obj);
}

static void snips_strip_measure(GtkWidget *strip, GtkOrientation orientation, int for_size,
                                int *minimum, int *natural, int *min_baseline, int *nat_baseline) {
    (void)for_size;
    *minimum = *natural = 0;
    if (min_baseline) *min_baseline = -1;
    if (nat_baseline) *nat_baseline = -1;
    if (orientation == GTK_ORIENTATION_HORIZONTAL) return;
    for (GtkWidget *c = gtk_widget_get_first_child(strip); c; c = gtk_widget_get_next_sibling(c)) {
        int height;
        gtk_widget_measure(c, orientation, -1, NULL, &height, NULL, NULL);
        *natural = MAX(*natural, height);
    }
    *minimum = *natural;
}

enum { SNIPS_CHIP_GAP = 2 };

static int snips_chip_width(GtkWidget *chip, int width) {
    int natural;
    gtk_widget_measure(chip, GTK_ORIENTATION_HORIZONTAL, -1, NULL, &natural, NULL, NULL);
    /* Even two exceptionally long custom names must fit together. */
    return MIN(natural, MAX(0, width - SNIPS_CHIP_GAP) / 2);
}

static void snips_strip_allocate(GtkWidget *widget, int width, int height, int baseline) {
    (void)baseline;
    SnipsStrip *strip = (SnipsStrip *)widget;
    GtkWidget *first = gtk_widget_get_first_child(widget);
    GtkWidget *active = NULL;
    const int gap = SNIPS_CHIP_GAP;
    int total = -gap, active_end = 0, space = width + gap;
    for (GtkWidget *c = first; c; c = gtk_widget_get_next_sibling(c)) {
        int size = snips_chip_width(c, width) + gap;
        total += size;
        if (gtk_widget_has_css_class(c, "active")) {
            active = c;
            active_end = total;
            space -= size;
        }
    }
    /* Recompute on resize and selection changes, including a rebuild while
     * unmapped. Inbox always starts at zero. No previous page's adjustment
     * or pre-layout tick can override this allocation. */
    bool reveal = strip->skip < 0 || width != strip->page_width;
    if (reveal) strip->wheel = 0;
    strip->page_width = width;
    /* Dropping a wide leading button can leave almost half a page unused.
     * Keep that slack on the leading side when the last tab is selected,
     * even when browsing back to earlier drop targets. */
    bool align_end = total > width && active && active == gtk_widget_get_last_child(widget);
    int skipped = 0, used = -gap;
    for (GtkWidget *c = first; c; c = gtk_widget_get_next_sibling(c)) {
        int size = snips_chip_width(c, width) + gap;
        if (c != active && total > width && (reveal ? active_end > width : skipped < strip->skip)) {
            total -= size;
            active_end -= size;
            skipped++;
            gtk_widget_set_child_visible(c, FALSE);
            continue;
        }
        if (c != active) space -= size;
        gboolean show = (c == active || space >= 0);
        gtk_widget_set_child_visible(c, show);
        if (show) used += size;
    }
    strip->skip = skipped;

    int x = align_end ? width - used : 0;
    for (GtkWidget *c = first; c; c = gtk_widget_get_next_sibling(c)) {
        if (!gtk_widget_get_child_visible(c)) continue;
        GtkAllocation rect = {x, 0, snips_chip_width(c, width), height};
        gtk_widget_size_allocate(c, &rect, -1);
        x += rect.width + gap;
    }
}

static void snips_strip_class_init(SnipsStripClass *klass) {
    G_OBJECT_CLASS(klass)->dispose = snips_strip_dispose;
    klass->measure = snips_strip_measure;
    klass->size_allocate = snips_strip_allocate;
}

static void snips_strip_init(SnipsStrip *strip) {
    strip->skip = -1;
    gtk_widget_set_hexpand(GTK_WIDGET(strip), TRUE);
}

static GtkWidget *current_chip_box(AppCtx *ctx) {
    return !strcmp(ctx->page, "snippets") ? ctx->snips_strip : ctx->chip_box;
}

bool emocon_is_snip_category(const char *name) {
    return name && *name && g_ascii_strcasecmp(name, "Inbox") && g_ascii_strcasecmp(name, "All") && g_ascii_strcasecmp(name, "Pinned")
        && g_ascii_strcasecmp(name, "Clipboard") && g_ascii_strcasecmp(name, "Archive")
        && g_ascii_strcasecmp(name, "Trash");
}

static bool can_manage_snip_category(const char *name) {
    return emocon_is_snip_category(name) && g_ascii_strcasecmp(name, "General")
        && g_ascii_strcasecmp(name, "Work") && g_ascii_strcasecmp(name, "Code")
        && g_ascii_strcasecmp(name, "Notes") && g_ascii_strcasecmp(name, "AI Prompts");
}

static void select_default_snips_tab(AppCtx *ctx) {
    const char *cat = "Inbox";
    if (!strcmp(ctx->snips_default_tab, "all")) cat = "All";
    else if (strcmp(ctx->snips_default_tab, "clipboard") == 0) cat = "Clipboard";
    else if (strcmp(ctx->snips_default_tab, "last") == 0 && ctx->snips_last_cat[0]) cat = ctx->snips_last_cat;
    g_strlcpy(ctx->active_cat, cat, sizeof(ctx->active_cat));
    emocon_utf8_truncate(ctx->active_cat, sizeof(ctx->active_cat) - 1);
}

void emocon_remember_snips_tab(AppCtx *ctx, const char *cat) {
    if (!g_ascii_strcasecmp(cat, "Trash") || strlen(cat) >= sizeof(ctx->snips_last_cat)) return;
    g_strlcpy(ctx->snips_last_cat, cat, sizeof(ctx->snips_last_cat));
    char *escaped = emocon_escape_tsv(cat);
    emocon_queue_cmdf(ctx, "SNIPS_SET_LAST_CAT\t%s", escaped);
    g_free(escaped);
}

static void on_manage_chip(GtkGestureClick *gesture, int presses, double x, double y, gpointer data) {
    (void)presses; (void)x; (void)y;
    GtkWidget *chip = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    emocon_open_cat_manage_sheet(data, g_object_get_data(G_OBJECT(chip), "chip_name"));
}

static void on_add_chip(GtkButton *btn, gpointer data) {
    (void)btn;
    emocon_open_cat_manage_sheet(data, NULL);
}

static void on_chip_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->in_editor) return;
    ctx->pending_enter_pick = false;
    g_clear_pointer(&ctx->pending_select_val_id, g_free);
    const char *cname = (const char *)g_object_get_data(G_OBJECT(btn), "chip_name");
    if (!cname) return;
    GtkWidget *row = current_chip_box(ctx);
    for (GtkWidget *c = gtk_widget_get_first_child(row); c; c = gtk_widget_get_next_sibling(c)) {
        if (c == GTK_WIDGET(btn)) gtk_widget_add_css_class(c, "active");
        else gtk_widget_remove_css_class(c, "active");
    }
    if (row == ctx->snips_strip) {
        ((SnipsStrip *)row)->skip = -1;
        gtk_widget_queue_allocate(row);
    } else {
        emocon_reveal_active_pill(GTK_WIDGET(btn));
    }
    if (strcmp(ctx->page, "snippets") == 0 || strcmp(ctx->page, "gifs") == 0) {
        emocon_dismiss_action_sheet(ctx);
        snprintf(ctx->active_cat, sizeof(ctx->active_cat), "%s", cname);
        emocon_utf8_truncate(ctx->active_cat, sizeof(ctx->active_cat) - 1);
        if (strcmp(ctx->page, "snippets") == 0) emocon_remember_snips_tab(ctx, cname);
        emocon_request_view(ctx, false);
        return;
    }
    if (!ctx->section_widgets) return;
    GtkWidget *hdr = (GtkWidget *)g_hash_table_lookup(ctx->section_widgets, cname);
    if (!hdr && ctx->view_pump) {
        flush_view_pump(ctx);
        hdr = (GtkWidget *)g_hash_table_lookup(ctx->section_widgets, cname);
    }
    if (!hdr) return;
    graphene_point_t pt;
    if (gtk_widget_compute_point(hdr, ctx->content_box, &GRAPHENE_POINT_INIT(0.0f, 0.0f), &pt)) {
        GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
        if (adj) {
            double max_v = fmax(0.0, gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj));
            double target = fmax(0.0, fmin(max_v, (double)pt.y - 4.0));
            gtk_adjustment_set_value(adj, target);
        }
        if (ctx->nav_cells && ctx->nav_cells->len > 0) {
            for (guint i = 0; i < ctx->nav_cells->len; i++) {
                GtkWidget *cw = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, i));
                graphene_point_t cpt;
                if (gtk_widget_compute_point(cw, ctx->content_box, &GRAPHENE_POINT_INIT(0.0f, 0.0f), &cpt)
                    && cpt.y >= pt.y) {
                    emocon_select_nav_cell(ctx, (int)i, false);
                    break;
                }
            }
        }
    }
}

static void scroll_chips(AppCtx *ctx, double delta, bool wheel) {
    if (!strcmp(ctx->page, "snippets")) {
        SnipsStrip *strip = (SnipsStrip *)ctx->snips_strip;
        /* A pixel jump could skip a wide drop target entirely. Advance one
         * whole button per detent and accumulate smooth touchpad events. */
        strip->wheel = wheel ? strip->wheel + delta : delta;
        int steps = (int)strip->wheel;
        if (!steps) return;
        strip->wheel -= steps;
        strip->skip = MAX(0, strip->skip + steps);
        gtk_widget_queue_allocate(ctx->snips_strip);
        return;
    }
    GtkAdjustment *adj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(ctx->chip_scroll));
    gtk_adjustment_set_value(adj, gtk_adjustment_get_value(adj) + delta * (wheel ? 60 : 160));
}

static void on_chip_scroll_left(GtkButton *btn, gpointer data) {
    (void)btn;
    scroll_chips(data, -1, false);
}

static void on_chip_scroll_right(GtkButton *btn, gpointer data) {
    (void)btn;
    scroll_chips(data, 1, false);
}

static gboolean on_chip_wheel_scroll(GtkEventControllerScroll *ctrl, double dx, double dy, gpointer data) {
    (void)ctrl;
    double delta = (fabs(dx) > 0.001) ? dx : dy;
    if (fabs(delta) < 0.001) return FALSE;
    scroll_chips(data, delta, true);
    return TRUE;
}

static void apply_chips_buf(AppCtx *ctx, char *buf) {
    bool snips = strcmp(ctx->page, "snippets") == 0;
    GtkWidget *row = current_chip_box(ctx);
    if (!row) return;
    if (snips) {
        snips_strip_clear(row);
        g_ptr_array_set_size(ctx->snips_categories, 0);
    } else {
        emocon_clear_box(row);
    }
    GtkWidget *first_btn = NULL;
    GtkWidget *matched_btn = NULL;
    char *save = NULL;
    for (char *next = strtok_r(buf, "\n", &save); next; next = strtok_r(NULL, "\n", &save)) {
        g_autofree char *decoded = snips ? emocon_unescape_tsv(next) : NULL;
        const char *line = decoded ? decoded : next;
        GtkWidget *b = gtk_button_new_with_label(line);
        gtk_widget_add_css_class(b, "emocon-chipbtn");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data_full(G_OBJECT(b), "chip_name", g_strdup(line), g_free);
        g_signal_connect(b, "clicked", G_CALLBACK(on_chip_clicked), ctx);
        if (snips && (!strcmp(line, "Inbox") || emocon_is_snip_category(line))) {
            g_ptr_array_add(ctx->snips_categories, g_strdup(!strcmp(line, "Inbox") ? "General" : line));
            if (can_manage_snip_category(line)) {
                GtkGesture *manage = gtk_gesture_click_new();
                gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(manage), GDK_BUTTON_SECONDARY);
                g_signal_connect(manage, "pressed", G_CALLBACK(on_manage_chip), ctx);
                gtk_widget_add_controller(b, GTK_EVENT_CONTROLLER(manage));
            }
        }
        if (snips && strcmp(line, "All") != 0 && strcmp(line, "Clipboard") != 0) {
            GtkDropTarget *cdt = gtk_drop_target_new(emocon_snip_drag_get_type(), GDK_ACTION_MOVE);
            gtk_drop_target_set_preload(cdt, TRUE);
            g_signal_connect(cdt, "enter", G_CALLBACK(on_chip_drop_enter), ctx);
            g_signal_connect(cdt, "motion", G_CALLBACK(on_chip_drop_enter), ctx);
            g_signal_connect(cdt, "leave", G_CALLBACK(on_chip_drop_leave), ctx);
            g_signal_connect(cdt, "drop", G_CALLBACK(on_chip_drop_accept), ctx);
            gtk_widget_add_controller(b, GTK_EVENT_CONTROLLER(cdt));
        }
        if (snips) {
            gtk_label_set_ellipsize(GTK_LABEL(gtk_button_get_child(GTK_BUTTON(b))), PANGO_ELLIPSIZE_END);
            if (can_manage_snip_category(line)) gtk_widget_set_tooltip_text(b, line);
            gtk_widget_set_parent(b, row);
        } else {
            gtk_box_append(GTK_BOX(row), b);
        }
        if (!first_btn) first_btn = b;
        if (ctx->active_cat[0] && (snips ? !g_ascii_strcasecmp(line, ctx->active_cat) : !strcmp(line, ctx->active_cat)))
            matched_btn = b;
    }
    if (snips) emocon_refresh_editor_cat_pills(ctx);
    if (matched_btn) {
        gtk_widget_add_css_class(matched_btn, "active");
    } else if (first_btn) {
        gtk_widget_add_css_class(first_btn, "active");
        if ((snips || !strcmp(ctx->page, "gifs")) && ctx->active_cat[0]) {
            g_strlcpy(ctx->active_cat, snips ? "Inbox" : "All", sizeof(ctx->active_cat));
            if (snips) emocon_remember_snips_tab(ctx, ctx->active_cat);
            emocon_request_view(ctx, false);
        }
    }
    if (!snips && !matched_btn)
        gtk_adjustment_set_value(gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(ctx->chip_scroll)), 0);
}

static const char *search_placeholder(const char *page) {
    if (!strcmp(page, "kaomoji")) return "Search kaomoji (e.g. shrug, bear, flip)";
    if (!strcmp(page, "symbols")) return "Search symbols (e.g. arrow, math, check)";
    if (!strcmp(page, "gifs")) return "Search GIFs...";
    if (!strcmp(page, "snippets")) return "Search snips, clips, #tag, is:code...";
    return "Search (e.g. laugh, fire, shrug)";
}

void emocon_update_tab_indicators(AppCtx *ctx) {
    if (ctx->snips_strip) {
        bool snips = !strcmp(ctx->page, "snippets");
        gtk_widget_set_visible(ctx->chip_scroll, !snips);
        gtk_widget_set_visible(ctx->snips_strip, snips);
    }
    if (ctx->search_entry)
        gtk_entry_set_placeholder_text(GTK_ENTRY(ctx->search_entry), search_placeholder(ctx->page));
    for (int i = 0; i < 5; i++) {
        if (!ctx->tab_btns[i]) continue;
        const char *pn = (const char *)g_object_get_data(G_OBJECT(ctx->tab_btns[i]), "page");
        bool active = (!ctx->in_settings && !ctx->in_shortcuts && strcmp(pn, ctx->page) == 0);
        if (active) gtk_widget_add_css_class(ctx->tab_btns[i], "active");
        else gtk_widget_remove_css_class(ctx->tab_btns[i], "active");
    }
}

void emocon_update_cat_indicators(AppCtx *ctx) {
    for (int i = 0; i < 6; i++) {
        bool active = (strcmp(EMOJI_CATS[i], ctx->active_cat) == 0);
        if (ctx->cat_btns[i]) {
            if (active) gtk_widget_add_css_class(ctx->cat_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->cat_btns[i], "active");
        }
    }
}

static bool can_leave_editor(AppCtx *ctx) {
    if (ctx->in_editor) emocon_close_snip_editor(ctx, false);
    return !ctx->in_editor;
}

static void on_settings_clicked(GtkButton *btn, gpointer data) {
    if (can_leave_editor(data)) emocon_on_settings_toggle(btn, data);
}

static void switch_to_page(AppCtx *ctx, const char *name) {
    if (!ctx || !name || !can_leave_editor(ctx)) return;
    ctx->pending_enter_pick = false;
    g_clear_pointer(&ctx->pending_select_val_id, g_free);
    if (strcmp(name, "gifs") != 0) {
        emocon_gif_pause_all(ctx, false);
    }
    snprintf(ctx->page, sizeof(ctx->page), "%s", name);
    if (strcmp(name, "snippets") == 0) select_default_snips_tab(ctx);
    else if (strcmp(name, "gifs") == 0) snprintf(ctx->active_cat, sizeof(ctx->active_cat), "All");
    else if (strcmp(name, "emoji") == 0) snprintf(ctx->active_cat, sizeof(ctx->active_cat), "%s", EMOJI_CATS[0]);
    if (ctx->in_settings) {
        emocon_discard_pending_gif_api_draft(ctx);
        ctx->gif_api_editing = false;
    }
    ctx->in_settings = false;
    ctx->in_shortcuts = false;
    if (ctx->gif_api_entry) gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
    emocon_dismiss_action_sheet(ctx);
    if (ctx->settings_btn) gtk_widget_remove_css_class(ctx->settings_btn, "active");
    if (ctx->stack) gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), "main");
    bool is_emoji = (strcmp(name, "emoji") == 0);
    if (ctx->cat_bar) gtk_widget_set_visible(ctx->cat_bar, is_emoji);
    if (ctx->chip_bar) gtk_widget_set_visible(ctx->chip_bar, !is_emoji);
    if (!is_emoji && ctx->tone_bar) gtk_widget_set_visible(ctx->tone_bar, FALSE);
    if (ctx->search_entry) gtk_widget_set_visible(ctx->search_entry, TRUE);
    emocon_update_tab_indicators(ctx);
    if (is_emoji) emocon_update_cat_indicators(ctx);
    else emocon_request_chips(ctx, name);
    ctx->view_needs_reload = false;
    emocon_request_view(ctx, false);
}

static void on_tab_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *name = (const char *)g_object_get_data(G_OBJECT(btn), "page");
    switch_to_page(ctx, name);
}

static void on_cat_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    ctx->pending_enter_pick = false;
    const char *cat = (const char *)g_object_get_data(G_OBJECT(btn), "cat");
    snprintf(ctx->active_cat, sizeof(ctx->active_cat), "%s", cat);
    emocon_update_cat_indicators(ctx);
    emocon_request_view(ctx, false);
}

void emocon_on_tone_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "tone"));
    ctx->tone_index = idx;
    char s[16]; snprintf(s, sizeof(s), "%d", idx);
    emocon_set_setting(ctx, "tone_index", s);
    emocon_redraw_tone_swatches(ctx);
    emocon_request_view(ctx, true);
}

static gboolean search_debounce_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    ctx->search_debounce_id = 0;
    emocon_request_view(ctx, false);
    return G_SOURCE_REMOVE;
}

static void on_search_changed(GtkEditable *ed, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->suppress_search_changed) return;
    ctx->pending_enter_pick = false;
    g_clear_pointer(&ctx->pending_select_val_id, g_free);
    const char *t = gtk_editable_get_text(ed);
    bool has = (t && t[0] != '\0');
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_SECONDARY, has ? "edit-clear-symbolic" : NULL);
    gtk_entry_set_icon_activatable(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_SECONDARY, has);
    snprintf(ctx->query, sizeof(ctx->query), "%s", t ? t : "");
    emocon_utf8_truncate(ctx->query, sizeof(ctx->query) - 1);
    if (ctx->search_debounce_id) {
        g_source_remove(ctx->search_debounce_id);
        ctx->search_debounce_id = 0;
    }
    if (!has) {
        emocon_request_view(ctx, false);
    } else {
        ctx->search_debounce_id = g_timeout_add(20, search_debounce_cb, ctx);
    }
}

static void on_search_icon_press(GtkEntry *entry, GtkEntryIconPosition pos, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (pos == GTK_ENTRY_ICON_SECONDARY) {
        gtk_editable_set_text(GTK_EDITABLE(entry), "");
        if (ctx->search_active) {
            ctx->search_active = false;
            if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
        }
    }
}

/* ---- Window lifecycle, keyboard shortcuts, and FFI entry points ---- */

void emocon_quit(AppCtx *ctx) {
    if (!ctx || !ctx->running || !can_leave_editor(ctx)) return;
    emocon_cancel_snip_request(ctx);
    emocon_cancel_file_dialog(ctx);
    emocon_flush_pending_edit(ctx);
    emocon_save_window_geometry(ctx);
    ctx->running = false;
    g_main_context_wakeup(NULL);
}

static gboolean bg_idle_trim_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->bg_trim_id = 0;
    if (!ctx->running || !ctx->win || gtk_widget_get_visible(ctx->win)) return G_SOURCE_REMOVE;
    emocon_clear_thumb_cache(ctx);
    if (!ctx->maint_done && strcmp(ctx->page, "gifs") != 0) {
        ctx->maint_done = true;
        emocon_queue_cmd(ctx, "MAINT");
    }
#if defined(__linux__) && defined(__GLIBC__)
    malloc_trim(0);
#endif
    return G_SOURCE_REMOVE;
}

static void reset_to_default_on_hide(AppCtx *ctx) {
    if (!ctx) return;
    g_clear_pointer(&ctx->pending_select_val_id, g_free);
    if (ctx->search_debounce_id) {
        g_source_remove(ctx->search_debounce_id);
        ctx->search_debounce_id = 0;
    }
    ctx->gif_online_search_deferred = false;
    bool was_overlay = (ctx->in_settings || ctx->in_shortcuts);
    bool need_reset = was_overlay
        || strcmp(ctx->page, "emoji") != 0
        || strcmp(ctx->active_cat, EMOJI_CATS[0]) != 0
        || ctx->query[0] != '\0';
    if (!need_reset) {
        if (ctx->scroll) {
            GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
            if (adj) gtk_adjustment_set_value(adj, 0.0);
        }
        return;
    }

    if (was_overlay) {
        emocon_discard_pending_gif_api_draft(ctx);
        ctx->gif_api_editing = false;
        if (ctx->gif_api_entry) gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
        ctx->in_settings = false;
        ctx->in_shortcuts = false;
        if (ctx->settings_btn) gtk_widget_remove_css_class(ctx->settings_btn, "active");
        if (ctx->stack) gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), "main");
    }

    emocon_gif_reset_online_view(ctx);
    snprintf(ctx->page, sizeof(ctx->page), "emoji");
    snprintf(ctx->active_cat, sizeof(ctx->active_cat), "%s", EMOJI_CATS[0]);
    ctx->query[0] = '\0';

    if (ctx->search_entry) {
        ctx->suppress_search_changed = true;
        gtk_editable_set_text(GTK_EDITABLE(ctx->search_entry), "");
        ctx->suppress_search_changed = false;
        gtk_entry_set_icon_from_icon_name(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_SECONDARY, NULL);
        gtk_entry_set_icon_activatable(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_SECONDARY, FALSE);
        gtk_widget_set_visible(ctx->search_entry, TRUE);
    }
    if (ctx->cat_bar) gtk_widget_set_visible(ctx->cat_bar, TRUE);
    if (ctx->chip_bar) gtk_widget_set_visible(ctx->chip_bar, FALSE);
    if (ctx->tone_bar) gtk_widget_set_visible(ctx->tone_bar, FALSE);
    emocon_update_tab_indicators(ctx);
    emocon_update_cat_indicators(ctx);
    ctx->view_needs_reload = false;
    emocon_request_view(ctx, false);
}

static bool hide_window_to_bg_capturing_target(AppCtx *ctx, bool has_preset_token, uint64_t *io_token) {
    if (!ctx || !ctx->running || !can_leave_editor(ctx)) return false;
    ctx->pending_enter_pick = false;
    ctx->show_generation++;
    if (ctx->remap_focus_id) {
        g_source_remove(ctx->remap_focus_id);
        ctx->remap_focus_id = 0;
    }
    ctx->restoring_focus = false;
    if (ctx->post_paste_close_id) {
        g_source_remove(ctx->post_paste_close_id);
        ctx->post_paste_close_id = 0;
    }
    if (ctx->activate_map_id) {
        g_source_remove(ctx->activate_map_id);
        ctx->activate_map_id = 0;
    }
    if (ctx->reinforce_pos_id) {
        g_source_remove(ctx->reinforce_pos_id);
        ctx->reinforce_pos_id = 0;
    }
    if (ctx->gif_online_debounce_id) {
        g_source_remove(ctx->gif_online_debounce_id);
        ctx->gif_online_debounce_id = 0;
    }
    emocon_flush_pending_edit(ctx);
    emocon_gif_pause_all(ctx, true);
    if (ctx->tick_id) {
        /* Zero timer wakeups while sleeping in background */
        g_source_remove(ctx->tick_id);
        ctx->tick_id = 0;
    }
    if (ctx->view_pump) {
        ctx->view_needs_reload = true;
        cancel_view_pump(ctx);
    }
    /* Defer thumbnail eviction & glibc heap trim by 2s so rapid toggles stay ~4-6ms
     * while long-running background idle drops RAM by ~11 MB at 0.00 wakeups/sec. */
    ctx->hotkey_checked = false;
    if (ctx->bg_trim_id) g_source_remove(ctx->bg_trim_id);
    ctx->bg_trim_id = g_timeout_add_seconds(2, bg_idle_trim_cb, ctx);
    emocon_save_window_geometry(ctx);
    emocon_dismiss_action_sheet(ctx);
    /* Capture the immutable target token BEFORE hiding Emocon so Mutter cannot auto-focus
     * an unrelated background window when Emocon unmaps. When caller already captured a
     * pick-time token (e.g. async online GIF download), preserve it (even 0 or INVALID)! */
    uint64_t tok = (has_preset_token && io_token) ? *io_token : emocon_bridge_peek_target();
    if (io_token) *io_token = tok;
    gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
    ctx->search_active = false;
    ctx->esc_cleared_search = false;
    if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
    gtk_widget_set_visible(ctx->win, FALSE);
    /* Reset search bar & active menu tab back to default Emoji while hidden so next open is fresh */
    reset_to_default_on_hide(ctx);
    /* GTK4 destroys and recreates the GdkX11Surface across hide/show; clear stale XID */
    ctx->xid = 0;
    ctx->pos_applied = false;
    ctx->pos_settled = false;
    ctx->has_init_target = false;
    /* Focus the captured target AFTER hiding Emocon so XWayland unmap never fights activation! */
    bool focused = false;
    if (tok != 0 && tok != EMOCON_TARGET_INVALID) {
        focused = emocon_bridge_focus_last();
    }
    /* Never abort an in-flight async IBus commit (e.g. XWayland web browser); let restore_prev_cb finish cleanly */
    if (!emocon_ibus_has_pending()) {
        emocon_ibus_restore_sync();
    }
    return focused;
}

static bool hide_window_to_bg(AppCtx *ctx) {
    return hide_window_to_bg_capturing_target(ctx, false, NULL);
}

void emocon_hide_or_quit(AppCtx *ctx) {
    if (!ctx || !ctx->running || !can_leave_editor(ctx)) return;
#ifndef __APPLE__
    if (ctx->keep_in_background && !getenv("EMOCON_SELFTEST")) {
        hide_window_to_bg(ctx);
        return;
    }
#endif
    ctx->pending_enter_pick = false;
    ctx->show_generation++;
    if (ctx->remap_focus_id) {
        g_source_remove(ctx->remap_focus_id);
        ctx->remap_focus_id = 0;
    }
    ctx->restoring_focus = false;
    if (ctx->post_paste_close_id) {
        g_source_remove(ctx->post_paste_close_id);
        ctx->post_paste_close_id = 0;
    }
    if (ctx->activate_map_id) {
        g_source_remove(ctx->activate_map_id);
        ctx->activate_map_id = 0;
    }
    if (ctx->reinforce_pos_id) {
        g_source_remove(ctx->reinforce_pos_id);
        ctx->reinforce_pos_id = 0;
    }
    if (ctx->gif_online_debounce_id) {
        g_source_remove(ctx->gif_online_debounce_id);
        ctx->gif_online_debounce_id = 0;
    }
    emocon_flush_pending_edit(ctx);
    emocon_quit(ctx);
}

#ifdef __linux__
static void show_window_from_bg(AppCtx *ctx, const char *target_page) {
    ctx->show_generation++;
    ctx->clip_fallback_hold = false;
    if (ctx->remap_focus_id) {
        g_source_remove(ctx->remap_focus_id);
        ctx->remap_focus_id = 0;
    }
    ctx->restoring_focus = false;
    if (ctx->clip_fallback_timeout_id) {
        g_source_remove(ctx->clip_fallback_timeout_id);
        ctx->clip_fallback_timeout_id = 0;
    }
    /* Cancel any delayed post-paste auto-close or idle heap trim on re-show */
    if (ctx->post_paste_close_id) {
        g_source_remove(ctx->post_paste_close_id);
        ctx->post_paste_close_id = 0;
    }
    if (ctx->bg_trim_id) {
        g_source_remove(ctx->bg_trim_id);
        ctx->bg_trim_id = 0;
    }
    if (target_page && target_page[0]) {
        switch_to_page(ctx, target_page);
    }
    /* Re-enable WM_HINTS.input BEFORE mapping so Mutter focuses the window on re-show */
    unsigned long pre_xid = emocon_get_window_xid(ctx);
    if (pre_xid) emocon_x11_set_accept_input(pre_xid, true);
    ctx->search_active = true;
    ctx->esc_cleared_search = false;
    emocon_prepare_show_pos(ctx);
    gtk_widget_set_visible(ctx->win, TRUE);
    gtk_window_present(GTK_WINDOW(ctx->win));
    gtk_widget_grab_focus(ctx->search_entry);
    gtk_editable_select_region(GTK_EDITABLE(ctx->search_entry), 0, -1);
    if (ctx->nav_cells && ctx->nav_cells->len > 0) {
        emocon_select_nav_cell(ctx, 0, false);
    }
    schedule_gif_playback_sync(ctx);
    if (!ctx->tick_id) {
        ctx->tick_id = g_timeout_add(120, emocon_on_window_tick, ctx);
    }
    if (ctx->view_needs_reload && !ctx->in_settings && !ctx->in_shortcuts) {
        ctx->view_needs_reload = false;
        emocon_request_view(ctx, false);
    }
    if (ctx->gif_online_search_deferred && ctx->gif_online_box && strcmp(ctx->page, "gifs") == 0) {
        ctx->gif_online_search_deferred = false;
        emocon_gif_schedule_online_query(ctx, ctx->query);
    }
    unsigned long xid = emocon_get_window_xid(ctx);
    if (xid) {
        ctx->xid = xid;
        emocon_x11_set_accept_input(xid, true);
        emocon_x11_set_window_states(xid, ctx->always_on_top, true);
        if (ctx->has_init_target) {
            emocon_x11_move_window(xid, ctx->init_tx, ctx->init_ty);
        }
        emocon_x11_activate_window(xid, 0);
    }
}

static gboolean on_sigusr1_toggle(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->running || !ctx->win) return G_SOURCE_CONTINUE;
    if (gtk_widget_get_visible(ctx->win)) {
        emocon_hide_or_quit(ctx);
    } else {
        show_window_from_bg(ctx, NULL);
    }
    return G_SOURCE_CONTINUE;
}

static gboolean on_sigusr2_snips(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->running || !ctx->win) return G_SOURCE_CONTINUE;
    if (gtk_widget_get_visible(ctx->win)) {
        if (!ctx->in_settings && !ctx->in_shortcuts && strcmp(ctx->page, "snippets") == 0) {
            emocon_hide_or_quit(ctx);
        } else {
            switch_to_page(ctx, "snippets");
            ctx->search_active = true;
            ctx->esc_cleared_search = false;
            gtk_window_present(GTK_WINDOW(ctx->win));
            if (ctx->search_entry) {
                gtk_widget_grab_focus(ctx->search_entry);
                gtk_editable_select_region(GTK_EDITABLE(ctx->search_entry), 0, -1);
            }
            if (ctx->xid) {
                emocon_x11_set_accept_input(ctx->xid, true);
                emocon_x11_activate_window(ctx->xid, 0);
            }
        }
    } else {
        show_window_from_bg(ctx, "snippets");
    }
    return G_SOURCE_CONTINUE;
}
#endif

static void on_close_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    emocon_hide_or_quit((AppCtx *)data);
}

static void step_submenu(AppCtx *ctx, int dir) {
    if (!ctx) return;
    if (strcmp(ctx->page, "emoji") == 0) {
        int cur = 0;
        for (int i = 0; i < 6; i++) {
            if (strcmp(EMOJI_CATS[i], ctx->active_cat) == 0) { cur = i; break; }
        }
        int next = (cur + dir + 6) % 6;
        if (ctx->cat_btns[next]) {
            on_cat_clicked(GTK_BUTTON(ctx->cat_btns[next]), ctx);
        }
        return;
    }
    GtkWidget *row = current_chip_box(ctx);
    if (!row) return;
    GPtrArray *chips = g_ptr_array_new();
    int cur = 0;
    int idx = 0;
    for (GtkWidget *c = gtk_widget_get_first_child(row); c; c = gtk_widget_get_next_sibling(c)) {
        if (!g_object_get_data(G_OBJECT(c), "chip_name")) continue;
        if (gtk_widget_has_css_class(c, "active")) cur = idx;
        g_ptr_array_add(chips, c);
        idx++;
    }
    if (chips->len > 0) {
        int next = (cur + dir + (int)chips->len) % (int)chips->len;
        GtkWidget *target = GTK_WIDGET(g_ptr_array_index(chips, next));
        on_chip_clicked(GTK_BUTTON(target), ctx);
    }
    g_ptr_array_free(chips, TRUE);
}

static gboolean on_key_pressed(GtkEventControllerKey *ctrl, guint keyval, guint keycode, GdkModifierType state, gpointer data) {
    (void)ctrl; (void)keycode;
    AppCtx *ctx = (AppCtx *)data;
    bool ctrl_held = (state & GDK_CONTROL_MASK) != 0;
    if (ctx->in_editor) {
        if (emocon_editor_handle_key(ctx, keyval, state)) return TRUE;
        bool leaving = ctrl_held && ((keyval >= GDK_KEY_1 && keyval <= GDK_KEY_5)
            || keyval == GDK_KEY_Tab || keyval == GDK_KEY_ISO_Left_Tab
            || keyval == GDK_KEY_slash || keyval == GDK_KEY_question
            || keyval == GDK_KEY_q || keyval == GDK_KEY_Q);
        if (!leaving) return FALSE;
        if (!can_leave_editor(ctx)) return TRUE;
    }
    bool shift_held = (state & GDK_SHIFT_MASK) != 0;
    bool alt_held = (state & GDK_ALT_MASK) != 0;
    bool sheet_open = (ctx->sheet_revealer && gtk_revealer_get_reveal_child(GTK_REVEALER(ctx->sheet_revealer)));
    GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(ctx->win));
    bool typing = focus && (GTK_IS_EDITABLE(focus)
        || (GTK_IS_TEXT_VIEW(focus) && gtk_text_view_get_editable(GTK_TEXT_VIEW(focus)))
        || (ctx->search_entry && (focus == ctx->search_entry || gtk_widget_is_ancestor(focus, ctx->search_entry))));
    bool preview_key = keyval == GDK_KEY_space && !typing && !ctrl_held && !alt_held && !shift_held
        && !(state & (GDK_SUPER_MASK | GDK_META_MASK));
    if (sheet_open && ctx->sheet_is_quicklook && (preview_key || keyval == GDK_KEY_Escape)) {
        emocon_dismiss_action_sheet(ctx);
        return TRUE;
    }

    if (ctrl_held && (keyval == GDK_KEY_q || keyval == GDK_KEY_Q)) {
        emocon_quit(ctx);
        return TRUE;
    }
    if (ctrl_held && (keyval == GDK_KEY_slash || keyval == GDK_KEY_question)) {
        if (ctx->in_shortcuts) emocon_close_overlays(ctx);
        else emocon_show_shortcuts(ctx);
        return TRUE;
    }
    if (keyval == GDK_KEY_Escape) {
        ctx->pending_enter_pick = false;
        if (sheet_open) {
            emocon_dismiss_action_sheet(ctx);
            return TRUE;
        }
        if (ctx->template_cancel || ctx->snip_read_cmd) {
            emocon_cancel_snip_request(ctx);
            return TRUE;
        }
        if (ctx->in_settings || ctx->in_shortcuts) {
            emocon_close_overlays(ctx);
            return TRUE;
        }
        if (ctx->query[0] != '\0') {
            gtk_editable_set_text(GTK_EDITABLE(ctx->search_entry), "");
            ctx->search_active = true;
            ctx->esc_cleared_search = true;
            gtk_widget_grab_focus(ctx->search_entry);
            return TRUE;
        }
        if (ctx->esc_cleared_search) {
            ctx->esc_cleared_search = false;
            gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
            ctx->search_active = false;
            return TRUE;
        }
        emocon_hide_or_quit(ctx);
        return TRUE;
    }

    if (ctx->in_settings && ctrl_held && shift_held && (keyval == GDK_KEY_Left || keyval == GDK_KEY_Right)) {
        emocon_step_settings_tab(ctx, keyval == GDK_KEY_Right ? 1 : -1);
        return TRUE;
    }

    if (sheet_open || ctx->in_settings || ctx->in_shortcuts) return FALSE;

    if (preview_key && strcmp(ctx->page, "snippets") == 0
        && ctx->nav_cells && ctx->sel_idx >= 0 && ctx->sel_idx < (int)ctx->nav_cells->len) {
        GtkWidget *cell = g_ptr_array_index(ctx->nav_cells, ctx->sel_idx);
        if (quicklook_cell(g_object_get_data(G_OBJECT(cell), "cell_data"))) return TRUE;
    }

    /* Ctrl+Z / Ctrl+Shift+Z / Ctrl+Y undo & redo deletions on Snippets & GIFs tabs when search is empty */
    if (ctrl_held && (strcmp(ctx->page, "snippets") == 0 || strcmp(ctx->page, "gifs") == 0) && ctx->query[0] == '\0') {
        if ((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && !shift_held) {
            on_undo_clicked(NULL, ctx);
            return TRUE;
        }
        if (((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && shift_held)
            || keyval == GDK_KEY_y || keyval == GDK_KEY_Y) {
            on_redo_clicked(NULL, ctx);
            return TRUE;
        }
    }

    /* Ctrl+Shift+Up/Down or Alt+Up/Down reorders the selected snip. */
    if (((ctrl_held && shift_held) || alt_held) && (keyval == GDK_KEY_Up || keyval == GDK_KEY_Down)
        && strcmp(ctx->page, "snippets") == 0 && ctx->query[0] == '\0'
        && strcmp(ctx->active_cat, "Trash") != 0) {
        if (ctx->nav_cells && ctx->nav_cells->len > 0) {
            int idx = (ctx->sel_idx >= 0 && ctx->sel_idx < (int)ctx->nav_cells->len) ? ctx->sel_idx : 0;
            GtkWidget *cw = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, idx));
            CellData *cd = cw ? (CellData *)g_object_get_data(G_OBJECT(cw), "cell_data") : NULL;
            if (cd && (strcmp(cd->kind, "snippet") == 0 || strcmp(cd->kind, "snippet_img") == 0)) {
                int dir = (keyval == GDK_KEY_Up) ? -1 : 1;
                char *et = emocon_escape_tsv(cd->val_id);
                char *ec = emocon_escape_tsv(ctx->active_cat);
                g_free(ctx->pending_select_val_id);
                ctx->pending_select_val_id = g_strdup(cd->val_id);
                emocon_queue_cmdf(ctx, "STEP_SNIP\t%s\t%s\t%d", et, ec, dir);
                g_free(et);
                g_free(ec);
                emocon_request_view(ctx, true);
                return TRUE;
            }
        }
    }

    /* Ctrl+Shift+Left/Right switches sub-menu (emoji category or chip section) */
    if (ctrl_held && shift_held && (keyval == GDK_KEY_Left || keyval == GDK_KEY_Right)) {
        step_submenu(ctx, keyval == GDK_KEY_Right ? 1 : -1);
        return TRUE;
    }

    /* Ctrl+1..5 or Ctrl+Tab / Ctrl+Shift+Tab switches top tabs */
    if (ctrl_held) {
        int tab_target = -1;
        if (keyval == GDK_KEY_1) tab_target = 0;
        else if (keyval == GDK_KEY_2) tab_target = 1;
        else if (keyval == GDK_KEY_3) tab_target = 2;
        else if (keyval == GDK_KEY_4) tab_target = 3;
        else if (keyval == GDK_KEY_5) tab_target = 4;
        else if (keyval == GDK_KEY_Tab || keyval == GDK_KEY_ISO_Left_Tab) {
            int cur = 0;
            const char *pnames[5] = { "emoji", "kaomoji", "symbols", "gifs", "snippets" };
            for (int i = 0; i < 5; i++) {
                if (strcmp(ctx->page, pnames[i]) == 0) { cur = i; break; }
            }
            tab_target = (cur + (shift_held ? 4 : 1)) % 5;
        }
        if (tab_target >= 0 && tab_target < 5 && ctx->tab_btns[tab_target]) {
            on_tab_clicked(GTK_BUTTON(ctx->tab_btns[tab_target]), ctx);
            return TRUE;
        }
    }

    /* Ctrl+Arrows (and plain Up/Down) move grid selection spatially across all sections */
    bool is_arrow = (keyval == GDK_KEY_Left || keyval == GDK_KEY_Right
                  || keyval == GDK_KEY_Up || keyval == GDK_KEY_Down);
    if (is_arrow && (ctrl_held || keyval == GDK_KEY_Up || keyval == GDK_KEY_Down)) {
        if (ctx->nav_cells && ctx->nav_cells->len > 0) {
            int cur = (ctx->sel_idx >= 0) ? ctx->sel_idx : 0;
            int next = cur;
            if (keyval == GDK_KEY_Right) next = cur + 1;
            else if (keyval == GDK_KEY_Left) next = cur - 1;
            else if (keyval == GDK_KEY_Down) next = find_vertical_neighbor(ctx, cur, 1);
            else if (keyval == GDK_KEY_Up) next = find_vertical_neighbor(ctx, cur, -1);
            emocon_select_nav_cell(ctx, next, true);
            return TRUE;
        }
    }

    /* Enter / Shift+Enter / Alt+Enter inserts the currently selected cell (flushing any pending 20ms search debounce) */
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        if (ctx->search_debounce_id) {
            g_source_remove(ctx->search_debounce_id);
            ctx->search_debounce_id = 0;
            ctx->pending_enter_pick = true;
            ctx->pending_enter_shift = shift_held;
            ctx->pending_enter_alt = alt_held;
            emocon_request_view(ctx, false);
            return TRUE;
        }
        if (ctx->nav_cells && ctx->nav_cells->len > 0) {
            int idx = (ctx->sel_idx >= 0 && ctx->sel_idx < (int)ctx->nav_cells->len) ? ctx->sel_idx : 0;
            GtkWidget *btn = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, idx));
            CellData *cd = btn ? (CellData *)g_object_get_data(G_OBJECT(btn), "cell_data") : NULL;
            if (cd) {
                trigger_cell_pick(btn, cd, true, shift_held, alt_held);
                return TRUE;
            }
        }
    }
    return FALSE;
}

static void on_grip_pressed(GtkGestureClick *g, int n_press, double x, double y, gpointer data) {
    (void)x; (void)y;
    AppCtx *ctx = (AppCtx *)data;
    if (n_press == 2) { emocon_on_reset_window(NULL, ctx); return; }
    GdkSurface *surf = gtk_native_get_surface(GTK_NATIVE(ctx->win));
    if (!surf || !GDK_IS_TOPLEVEL(surf)) return;
    GdkEvent *ev = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(g));
    double ex = 0, ey = 0;
    if (ev) gdk_event_get_position(ev, &ex, &ey);
    gdk_toplevel_begin_resize(
        GDK_TOPLEVEL(surf), GDK_SURFACE_EDGE_SOUTH_EAST,
        gtk_event_controller_get_current_event_device(GTK_EVENT_CONTROLLER(g)),
        1, ex, ey, gtk_event_controller_get_current_event_time(GTK_EVENT_CONTROLLER(g)));
}

static void on_css_changed(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent ev, gpointer data) {
    (void)m; (void)f; (void)o;
    AppCtx *ctx = (AppCtx *)data;
    if (ev == G_FILE_MONITOR_EVENT_CHANGED
        || ev == G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT
        || ev == G_FILE_MONITOR_EVENT_CREATED
        || ev == G_FILE_MONITOR_EVENT_MOVED_IN
        || ev == G_FILE_MONITOR_EVENT_RENAMED) {
        gtk_css_provider_load_from_path(ctx->css_provider, ctx->css_path);
    }
}

/* Tighten ~/.config/emocon (0700) and config.json (0600) on POSIX without following symlinks */
static void tighten_config_dir_perms(void) {
#ifndef _WIN32
    char *dir = host_storage_subdir("XDG_CONFIG_HOME", NULL, ".config", NULL, NULL);
    if (g_file_test(dir, G_FILE_TEST_IS_SYMLINK)) {
        g_free(dir);
        return;
    }
    g_mkdir_with_parents(dir, 0700);
    if (g_file_test(dir, G_FILE_TEST_IS_SYMLINK) || !g_file_test(dir, G_FILE_TEST_IS_DIR)) {
        g_free(dir);
        return;
    }
    g_chmod(dir, 0700);
    char *cfg = g_build_filename(dir, "config.json", NULL);
    if (g_file_test(cfg, G_FILE_TEST_IS_REGULAR) && !g_file_test(cfg, G_FILE_TEST_IS_SYMLINK)) {
        g_chmod(cfg, 0600);
    }
    g_free(cfg);
    g_free(dir);
#endif
}

static char *resolve_self_exe_dir(void) {
    char *dir = NULL;
#ifdef __linux__
    size_t cap = 4096;
    while (cap <= 65536) {
        char *buf = (char *)g_malloc(cap);
        ssize_t n = readlink("/proc/self/exe", buf, cap - 1);
        if (n < 0) {
            g_free(buf);
            break;
        }
        if ((size_t)n < cap - 1) {
            buf[n] = '\0';
            dir = g_path_get_dirname(buf);
            g_free(buf);
            break;
        }
        g_free(buf);
        cap *= 2;
    }
#elif defined(_WIN32)
    DWORD cap = 4096;
    while (cap <= 32768) {
        wchar_t *wbuf = (wchar_t *)g_malloc((size_t)cap * sizeof(wchar_t));
        DWORD wn = GetModuleFileNameW(NULL, wbuf, cap);
        if (wn == 0) {
            g_free(wbuf);
            break;
        }
        if (wn < cap) {
            char *u8 = g_utf16_to_utf8((const gunichar2 *)wbuf, (glong)wn, NULL, NULL, NULL);
            g_free(wbuf);
            if (u8) {
                dir = g_path_get_dirname(u8);
                g_free(u8);
            }
            break;
        }
        g_free(wbuf);
        cap *= 2;
    }
#elif defined(__APPLE__)
    uint32_t sz = 0;
    _NSGetExecutablePath(NULL, &sz);
    if (sz > 0 && sz <= 65536) {
        char *raw = (char *)g_malloc(sz);
        if (_NSGetExecutablePath(raw, &sz) == 0) {
            char *resolved = realpath(raw, NULL);
            dir = g_path_get_dirname(resolved ? resolved : raw);
            free(resolved);
        }
        g_free(raw);
    }
#endif
    return dir;
}

#ifdef _WIN32
static HANDLE g_inst_mutex = NULL;
static HANDLE g_win32_wake_ev = NULL;
static HANDLE g_win32_quit_ev = NULL;
static HANDLE g_win32_stop_ev = NULL;
static HANDLE g_win32_payload_map = NULL;
static HANDLE g_win32_ipc_thread = NULL;

static void win32_take_wake_payload(char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!g_win32_payload_map) return;
    char *view = (char *)MapViewOfFile(g_win32_payload_map, FILE_MAP_ALL_ACCESS, 0, 0, 1024);
    if (!view) return;
    view[511] = '\0';
    snprintf(out, out_cap, "%s", view);
    view[0] = '\0';
    UnmapViewOfFile(view);
}

static gboolean win32_ipc_wake_idle(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->running || !ctx->win || !can_leave_editor(ctx)) return G_SOURCE_REMOVE;
    char arg[512];
    win32_take_wake_payload(arg, sizeof(arg));

    bool is_toggle = (arg[0] == '\0' || strcmp(arg, "__toggle__") == 0);
    bool is_snips = (strcmp(arg, "snippets") == 0);
    if (is_toggle && gtk_widget_get_visible(ctx->win)) {
        hide_window_to_bg(ctx);
        return G_SOURCE_REMOVE;
    }
    if (is_snips && gtk_widget_get_visible(ctx->win)
        && strcmp(ctx->page, "snippets") == 0 && !ctx->in_settings && !ctx->in_shortcuts) {
        hide_window_to_bg(ctx);
        return G_SOURCE_REMOVE;
    }

    const char *req_page = NULL;
    const char *req_query = NULL;
    char page_buf[32] = {0};
    if (is_snips) {
        req_page = "snippets";
    } else if (strncmp(arg, "page:", 5) == 0) {
        const char *p = arg + 5;
        if (strcmp(p, "emoji") == 0 || strcmp(p, "kaomoji") == 0
            || strcmp(p, "symbols") == 0 || strcmp(p, "gifs") == 0
            || strcmp(p, "snippets") == 0) {
            req_page = p;
        }
    } else if (strncmp(arg, "query:", 6) == 0) {
        const char *rest = arg + 6;
        const char *tab = strchr(rest, '\t');
        if (tab) {
            size_t plen = (size_t)(tab - rest);
            if (plen < sizeof(page_buf)) {
                memcpy(page_buf, rest, plen);
                page_buf[plen] = '\0';
                if (strcmp(page_buf, "emoji") == 0 || strcmp(page_buf, "kaomoji") == 0
                    || strcmp(page_buf, "symbols") == 0 || strcmp(page_buf, "gifs") == 0
                    || strcmp(page_buf, "snippets") == 0) {
                    req_page = page_buf;
                }
            }
            req_query = tab + 1;
        } else {
            req_query = rest;
        }
    } else if (strcmp(arg, "emoji") == 0 || strcmp(arg, "kaomoji") == 0
        || strcmp(arg, "symbols") == 0 || strcmp(arg, "gifs") == 0) {
        req_page = arg;
    }

    ctx->show_generation++;
    ctx->clip_fallback_hold = false;
    if (ctx->clip_fallback_timeout_id) {
        g_source_remove(ctx->clip_fallback_timeout_id);
        ctx->clip_fallback_timeout_id = 0;
    }
    if (ctx->bg_trim_id) {
        g_source_remove(ctx->bg_trim_id);
        ctx->bg_trim_id = 0;
    }
    if (req_page && req_page[0]) {
        switch_to_page(ctx, req_page);
    }
    ctx->search_active = true;
    ctx->esc_cleared_search = false;
    if (!gtk_widget_get_visible(ctx->win)) {
        emocon_prepare_show_pos(ctx);
        gtk_widget_set_visible(ctx->win, TRUE);
    }
    gtk_window_present(GTK_WINDOW(ctx->win));
    if (ctx->search_entry) {
        if (req_query && req_query[0]) {
            gtk_editable_set_text(GTK_EDITABLE(ctx->search_entry), req_query);
            gtk_editable_set_position(GTK_EDITABLE(ctx->search_entry), -1);
        } else {
            gtk_widget_grab_focus(ctx->search_entry);
            gtk_editable_select_region(GTK_EDITABLE(ctx->search_entry), 0, -1);
        }
    }
    if (!ctx->tick_id) {
        ctx->tick_id = g_timeout_add(120, emocon_on_window_tick, ctx);
    }
    if (ctx->view_needs_reload && !ctx->in_settings && !ctx->in_shortcuts) {
        ctx->view_needs_reload = false;
        emocon_request_view(ctx, false);
    }
    return G_SOURCE_REMOVE;
}

static gboolean win32_ipc_quit_idle(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (ctx && ctx->running) {
        emocon_flush_pending_edit(ctx);
        emocon_quit(ctx);
    }
    return G_SOURCE_REMOVE;
}

static DWORD WINAPI win32_ipc_thread_proc(LPVOID param) {
    AppCtx *ctx = (AppCtx *)param;
    HANDLE evs[3] = { g_win32_stop_ev, g_win32_quit_ev, g_win32_wake_ev };
    for (;;) {
        DWORD r = WaitForMultipleObjects(3, evs, FALSE, INFINITE);
        if (r == WAIT_OBJECT_0) {
            break;
        } else if (r == WAIT_OBJECT_0 + 1) {
            /* An unsaved editor can veto quit. Keep listening until stop. */
            g_idle_add(win32_ipc_quit_idle, ctx);
        } else if (r == WAIT_OBJECT_0 + 2) {
            g_idle_add(win32_ipc_wake_idle, ctx);
        } else {
            break;
        }
    }
    return 0;
}

static void start_win32_ipc_listener(AppCtx *ctx) {
    if (!ctx || getenv("EMOCON_SELFTEST") || getenv("EMOCON_NO_SINGLE_INSTANCE")) return;
    g_win32_stop_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_win32_quit_ev = CreateEventW(NULL, FALSE, FALSE, L"Local\\EmoconQuitEvent");
    g_win32_wake_ev = CreateEventW(NULL, FALSE, FALSE, L"Local\\EmoconWakeEvent");
    g_win32_payload_map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 1024, L"Local\\EmoconWakePayload");
    if (g_win32_stop_ev && g_win32_quit_ev && g_win32_wake_ev) {
        g_win32_ipc_thread = CreateThread(NULL, 0, win32_ipc_thread_proc, ctx, 0, NULL);
    }
}

static void stop_win32_ipc_listener(void) {
    if (g_win32_stop_ev) SetEvent(g_win32_stop_ev);
    if (g_win32_ipc_thread) {
        WaitForSingleObject(g_win32_ipc_thread, INFINITE);
        CloseHandle(g_win32_ipc_thread);
        g_win32_ipc_thread = NULL;
    }
    if (g_win32_payload_map) { CloseHandle(g_win32_payload_map); g_win32_payload_map = NULL; }
    if (g_win32_wake_ev) { CloseHandle(g_win32_wake_ev); g_win32_wake_ev = NULL; }
    if (g_win32_quit_ev) { CloseHandle(g_win32_quit_ev); g_win32_quit_ev = NULL; }
    if (g_win32_stop_ev) { CloseHandle(g_win32_stop_ev); g_win32_stop_ev = NULL; }
}
#else
static int g_inst_lock_fd = -1;
static int g_legacy_lock_fd = -1;
#ifdef __linux__
static GDBusConnection *g_early_dbus_bus = NULL;
static const char EMOCON_INST_BUS[] = "io.github.reneromero08.Emocon.Instance";
#endif
#endif

static void release_instance_lock(void) {
#ifdef _WIN32
    if (g_inst_mutex) {
        CloseHandle(g_inst_mutex);
        g_inst_mutex = NULL;
    }
#else
#ifdef __linux__
    if (g_early_dbus_bus) {
        GVariant *rel = g_dbus_connection_call_sync(
            g_early_dbus_bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
            "ReleaseName", g_variant_new("(s)", EMOCON_INST_BUS),
            G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 200, NULL, NULL);
        if (rel) g_variant_unref(rel);
        g_object_unref(g_early_dbus_bus);
        g_early_dbus_bus = NULL;
    }
#endif
    if (g_legacy_lock_fd >= 0) {
        close(g_legacy_lock_fd);
        g_legacy_lock_fd = -1;
    }
    if (g_inst_lock_fd >= 0) {
        close(g_inst_lock_fd);
        g_inst_lock_fd = -1;
    }
#endif
}

void emocon_host_release_instance_lock(void) {
    release_instance_lock();
}

/* Returns: 1 = reserved (or no session bus), 0 = busy (another owner exists), 2 = ambiguous bus error (fail closed). */
uint64_t emocon_host_reserve_dbus_instance(void) {
#ifdef __linux__
    if (getenv("EMOCON_SELFTEST") || getenv("EMOCON_NO_SINGLE_INSTANCE")) return 1;
    if (g_early_dbus_bus && !g_dbus_connection_is_closed(g_early_dbus_bus)) return 1;
    if (g_early_dbus_bus) {
        g_object_unref(g_early_dbus_bus);
        g_early_dbus_bus = NULL;
    }
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!bus) return 1;
    GError *err = NULL;
    GVariant *rn = g_dbus_connection_call_sync(
        bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "RequestName", g_variant_new("(su)", EMOCON_INST_BUS, (guint32)0x4),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 300, NULL, &err);
    if (err) {
        g_error_free(err);
        g_object_unref(bus);
        return 2;
    }
    guint32 reply = 0;
    if (rn) {
        g_variant_get(rn, "(u)", &reply);
        g_variant_unref(rn);
    }
    if (reply != 1 && reply != 4) {
        g_object_unref(bus);
        return 0;
    }
    g_early_dbus_bus = bus;
    return 1;
#else
    return 1;
#endif
}

#ifdef __linux__
static bool read_small_proc_file(const char *path, char *buf, size_t cap, ssize_t *out_len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t total = 0;
    while (total < (ssize_t)(cap - 1)) {
        ssize_t n = read(fd, buf + total, (size_t)((ssize_t)(cap - 1) - total));
        if (n <= 0) break;
        total += n;
    }
    close(fd);
    buf[total] = '\0';
    if (out_len) *out_len = total;
    return total > 0;
}

static bool paths_same_canonical(const char *a, const char *b) {
    if (!a || !*a || !b || !*b) return false;
    char *ra = realpath(a, NULL);
    char *rb = realpath(b, NULL);
    const char *pa = ra ? ra : a;
    const char *pb = rb ? rb : b;
    size_t la = strlen(pa), lb = strlen(pb);
    while (la > 1 && pa[la - 1] == '/') la--;
    while (lb > 1 && pb[lb - 1] == '/') lb--;
    bool eq = (la == lb && memcmp(pa, pb, la) == 0);
    free(ra);
    free(rb);
    return eq;
}

static bool proc_uses_same_profile_cfg(pid_t pid, const char *target_cfg_dir) {
    char pbuf[64];
    snprintf(pbuf, sizeof(pbuf), "/proc/%ld/comm", (long)pid);
    char comm[64];
    if (!read_small_proc_file(pbuf, comm, sizeof(comm), NULL)) return false;
    size_t clen = strlen(comm);
    while (clen > 0 && (comm[clen - 1] == '\n' || comm[clen - 1] == '\r')) comm[--clen] = '\0';
    bool is_emocon = (strcmp(comm, "emocon-blood") == 0 || strcmp(comm, "emocon") == 0);
    if (!is_emocon) {
        char exe_link[PATH_MAX];
        snprintf(pbuf, sizeof(pbuf), "/proc/%ld/exe", (long)pid);
        ssize_t n = readlink(pbuf, exe_link, sizeof(exe_link) - 1);
        if (n > 0) {
            exe_link[n] = '\0';
            if (n > 10 && strcmp(exe_link + n - 10, " (deleted)") == 0) {
                exe_link[n - 10] = '\0';
            }
            const char *slash = strrchr(exe_link, '/');
            const char *base = slash ? (slash + 1) : exe_link;
            is_emocon = (strcmp(base, "emocon-blood") == 0 || strcmp(base, "emocon") == 0);
        }
    }
    if (!is_emocon) return false;

    snprintf(pbuf, sizeof(pbuf), "/proc/%ld/environ", (long)pid);
    char *env_buf = (char *)g_malloc(65536);
    ssize_t elen = 0;
    bool got = read_small_proc_file(pbuf, env_buf, 65536, &elen);
    if (!got) {
        g_free(env_buf);
        return false;
    }
    const char *xdg_cfg = NULL;
    const char *home_v = NULL;
    bool skip_selftest = false;
    for (ssize_t off = 0; off < elen; ) {
        const char *entry = env_buf + off;
        size_t sl = strlen(entry);
        if (strncmp(entry, "XDG_CONFIG_HOME=", 16) == 0) xdg_cfg = entry + 16;
        else if (strncmp(entry, "HOME=", 5) == 0) home_v = entry + 5;
        else if (strncmp(entry, "EMOCON_SELFTEST=", 16) == 0 && entry[16] != '\0') skip_selftest = true;
        else if (strncmp(entry, "EMOCON_NO_SINGLE_INSTANCE=", 26) == 0 && entry[26] != '\0') skip_selftest = true;
        off += (ssize_t)sl + 1;
    }
    bool same = false;
    if (!skip_selftest) {
        char other_cfg[PATH_MAX];
        other_cfg[0] = '\0';
        if (xdg_cfg && xdg_cfg[0] == '/') {
            snprintf(other_cfg, sizeof(other_cfg), "%s/emocon", xdg_cfg);
        } else if (home_v && home_v[0] == '/') {
            snprintf(other_cfg, sizeof(other_cfg), "%s/.config/emocon", home_v);
        }
        if (other_cfg[0]) {
            same = paths_same_canonical(other_cfg, target_cfg_dir);
        }
    }
    g_free(env_buf);
    return same;
}
#endif

/* Returns 1 if an incompatible older Emocon resident (legacy cache_dir/instance.lock or pre-lock process)
 * is actively using the same profile config_dir; 2 on legacy lock inspection/creation error; 0 if clear. */
uint64_t emocon_host_check_profile_conflicts(
    const uint8_t *cfg_dir, size_t cfg_dir_len,
    const uint8_t *legacy_lock_path, size_t legacy_lock_len)
{
    if (getenv("EMOCON_SELFTEST") || getenv("EMOCON_NO_SINGLE_INSTANCE")) return 0;
#ifndef _WIN32
    if (legacy_lock_path && legacy_lock_len > 0) {
        char *lp = g_strndup((const char *)legacy_lock_path, legacy_lock_len);
        char *dir = g_path_get_dirname(lp);
        if (dir && dir[0] && g_mkdir_with_parents(dir, 0700) != 0) {
            g_free(dir);
            g_free(lp);
            return 2;
        }
        g_free(dir);
        int open_flags = O_RDWR | O_CREAT | O_CLOEXEC;
#ifdef O_NOFOLLOW
        open_flags |= O_NOFOLLOW;
#endif
        int fd = open(lp, open_flags, 0600);
        g_free(lp);
        if (fd < 0) {
            return 2;
        }
        /* Skip when legacy_lock_path resolves to the EXACT SAME inode as our already-held
         * g_inst_lock_fd (e.g. XDG_CONFIG_HOME == XDG_CACHE_HOME or symlinked roots)! */
        bool same_inode = false;
        if (g_inst_lock_fd >= 0) {
            struct stat st_cur, st_leg;
            if (fstat(g_inst_lock_fd, &st_cur) != 0 || fstat(fd, &st_leg) != 0) {
                close(fd);
                return 2;
            }
            if (st_cur.st_dev == st_leg.st_dev && st_cur.st_ino == st_leg.st_ino) {
                same_inode = true;
            }
        }
        if (!same_inode) {
            if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
                int saved = errno;
                close(fd);
                if (saved == EWOULDBLOCK || saved == EAGAIN) return 1;
                return 2;
            }
            /* Keep any distinct legacy cache lock held for the FULL process lifetime so
             * an older cache-lock-only Emocon cannot start concurrently alongside us! */
            if (g_legacy_lock_fd >= 0) close(g_legacy_lock_fd);
            g_legacy_lock_fd = fd;
        } else {
            close(fd);
        }
    }
#endif
#ifdef __linux__
    if (cfg_dir && cfg_dir_len > 0) {
        char *target_cfg = g_strndup((const char *)cfg_dir, cfg_dir_len);
        struct stat self_exe_st;
        bool has_self_exe = (stat("/proc/self/exe", &self_exe_st) == 0);
        DIR *dp = opendir("/proc");
        if (dp) {
            uid_t my_uid = getuid();
            pid_t my_pid = getpid();
            struct dirent *de;
            while ((de = readdir(dp)) != NULL) {
                if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
                char *endp = NULL;
                long lpid = strtol(de->d_name, &endp, 10);
                if (!endp || *endp != '\0' || lpid <= 0 || (pid_t)lpid == my_pid) continue;
                char dir_p[64];
                snprintf(dir_p, sizeof(dir_p), "/proc/%ld", lpid);
                struct stat st;
                if (stat(dir_p, &st) != 0 || st.st_uid != my_uid) continue;
                /* Any other process running the EXACT SAME lock-aware binary inode cannot mutate
                 * profile state without holding instance.lock (which we already hold), so skip
                 * transient forwarding launches while still blocking incompatible older binaries. */
                if (has_self_exe) {
                    char exe_p[80];
                    struct stat other_exe_st;
                    snprintf(exe_p, sizeof(exe_p), "/proc/%ld/exe", lpid);
                    if (stat(exe_p, &other_exe_st) == 0
                        && other_exe_st.st_dev == self_exe_st.st_dev
                        && other_exe_st.st_ino == self_exe_st.st_ino) {
                        continue;
                    }
                }
                if (proc_uses_same_profile_cfg((pid_t)lpid, target_cfg)) {
                    closedir(dp);
                    g_free(target_cfg);
                    return 1;
                }
            }
            closedir(dp);
        }
        g_free(target_cfg);
    }
#else
    (void)cfg_dir; (void)cfg_dir_len;
#endif
    return 0;
}

/* Returns: 1 = lock is free/absent within timeout_ms, 0 = still held after timeout_ms, 2 = error. */
uint64_t emocon_host_wait_lock_released(
    const uint8_t *lock_path, size_t lock_path_len, uint64_t timeout_ms)
{
    if (getenv("EMOCON_SELFTEST") || getenv("EMOCON_NO_SINGLE_INSTANCE")) return 1;
    uint64_t waited = 0;
#ifdef _WIN32
    (void)lock_path; (void)lock_path_len;
    for (;;) {
        HANDLE h = CreateMutexW(NULL, FALSE, L"Local\\EmoconSingleInstance");
        if (!h) return 2;
        bool busy = (GetLastError() == ERROR_ALREADY_EXISTS);
        CloseHandle(h);
        if (!busy) return 1;
        if (waited >= timeout_ms) return 0;
        Sleep(25);
        waited += 25;
    }
#else
    if (!lock_path || lock_path_len == 0) return 2;
    char *p = g_strndup((const char *)lock_path, lock_path_len);
    for (;;) {
        int fd = open(p, O_RDWR | O_CLOEXEC);
        if (fd < 0) {
            int saved = errno;
            g_free(p);
            return (saved == ENOENT) ? 1 : 2;
        }
        if (flock(fd, LOCK_EX | LOCK_NB) == 0) {
            close(fd);
            g_free(p);
            return 1;
        }
        int saved = errno;
        close(fd);
        if (saved != EWOULDBLOCK && saved != EAGAIN) {
            g_free(p);
            return 2;
        }
        if (waited >= timeout_ms) {
            g_free(p);
            return 0;
        }
        g_usleep(25000);
        waited += 25;
    }
#endif
}

/* Returns: 1 = acquired, 0 = busy (held by another instance), 2 = error (fail closed). */
uint64_t emocon_host_acquire_instance_lock(const uint8_t *lock_path, size_t lock_path_len) {
    if (getenv("EMOCON_SELFTEST") || getenv("EMOCON_NO_SINGLE_INSTANCE")) return 1;
#ifdef _WIN32
    (void)lock_path; (void)lock_path_len;
    if (g_inst_mutex) return 1;
    HANDLE h = CreateMutexW(NULL, FALSE, L"Local\\EmoconSingleInstance");
    if (!h) return 2;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(h);
        return 0;
    }
    g_inst_mutex = h;
    return 1;
#else
    if (g_inst_lock_fd >= 0) return 1;
    if (!lock_path || lock_path_len == 0) return 2;
    char *p = g_strndup((const char *)lock_path, lock_path_len);
    char *parent = g_path_get_dirname(p);
    if (parent && *parent && g_mkdir_with_parents(parent, 0700) != 0) {
        g_free(parent);
        g_free(p);
        return 2;
    }
    g_free(parent);
    int fd = open(p, O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    g_free(p);
    if (fd < 0) return 2;
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        int saved_err = errno;
        close(fd);
        return (saved_err == EWOULDBLOCK || saved_err == EAGAIN) ? 0 : 2;
    }
    g_inst_lock_fd = fd;
    return 1;
#endif
}

/* ---- FFI entry points driven by Blood's main loop ---- */

#ifdef __linux__
static const char EMOCON_INST_PATH[] = "/io/github/reneromero08/Emocon/Instance";
static const char EMOCON_INST_IFACE[] = "io.github.reneromero08.Emocon.Instance";
static const char EMOCON_INST_XML[] =
    "<node>"
    "  <interface name='io.github.reneromero08.Emocon.Instance'>"
    "    <method name='Activate'>"
    "      <arg type='s' name='arg' direction='in'/>"
    "      <arg type='b' name='ok' direction='out'/>"
    "    </method>"
    "  </interface>"
    "</node>";

static void show_and_focus_page(AppCtx *ctx, const char *page, const char *query_opt) {
    if (!ctx || !ctx->running || !ctx->win || !can_leave_editor(ctx)) return;
    const char *tgt = (page && page[0]) ? page : NULL;
    if (gtk_widget_get_visible(ctx->win)) {
        if (tgt) switch_to_page(ctx, tgt);
        ctx->search_active = true;
        ctx->esc_cleared_search = false;
        gtk_window_present(GTK_WINDOW(ctx->win));
        if (ctx->search_entry) {
            gtk_widget_grab_focus(ctx->search_entry);
            gtk_editable_select_region(GTK_EDITABLE(ctx->search_entry), 0, -1);
        }
        if (ctx->xid) {
            emocon_x11_set_accept_input(ctx->xid, true);
            emocon_x11_activate_window(ctx->xid, 0);
        }
    } else {
        show_window_from_bg(ctx, tgt);
    }
    if (query_opt && query_opt[0] && ctx->search_entry) {
        gtk_editable_set_text(GTK_EDITABLE(ctx->search_entry), query_opt);
        gtk_editable_set_position(GTK_EDITABLE(ctx->search_entry), -1);
    }
}

static bool self_matches_install_dir(const char *target_dir) {
    if (!target_dir || !*target_dir) return false;
    char *self_dir = resolve_self_exe_dir();
    if (!self_dir) return false;
    char *self_real = realpath(self_dir, NULL);
    char *tgt_real = realpath(target_dir, NULL);
    const char *s = self_real ? self_real : self_dir;
    const char *t = tgt_real ? tgt_real : target_dir;
    size_t tlen = strlen(t);
    while (tlen > 1 && t[tlen - 1] == '/') tlen--;
    bool match = (strncmp(s, t, tlen) == 0 && (s[tlen] == '\0' || s[tlen] == '/'));
    free(self_real);
    free(tgt_real);
    g_free(self_dir);
    return match;
}

static void on_instance_dbus_call(
    GDBusConnection *conn, const gchar *sender, const gchar *obj_path,
    const gchar *iface_name, const gchar *method_name, GVariant *params,
    GDBusMethodInvocation *inv, gpointer user_data)
{
    (void)conn; (void)sender; (void)obj_path; (void)iface_name;
    AppCtx *ctx = (AppCtx *)user_data;
    if (strcmp(method_name, "Activate") == 0) {
        const char *arg = "";
        g_variant_get(params, "(&s)", &arg);
        if (ctx && ctx->running) {
            if (strcmp(arg, "__quit__") == 0) {
                emocon_flush_pending_edit(ctx);
                emocon_quit(ctx);
                g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", !ctx->running));
                return;
            }
            if (strncmp(arg, "quit_dir:", 9) == 0) {
                if (self_matches_install_dir(arg + 9)) {
                    emocon_flush_pending_edit(ctx);
                    emocon_quit(ctx);
                    g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", !ctx->running));
                } else {
                    g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", FALSE));
                }
                return;
            }
            if (arg && strcmp(arg, "private_copy") == 0) {
                emocon_cancel_clip_reads(ctx);
                emocon_gif_discard_pending_restore(ctx);
                ctx->private_burst_until_us = 0;
                ctx->skip_next_clip_until_us = g_get_monotonic_time() + (5 * G_USEC_PER_SEC);
                bool copied = emocon_bridge_copy_selection();
                if (copied) {
                    send_desktop_notification("Emocon — Private copy", "Copy requested. The next copy will skip history.");
                } else {
                    send_desktop_notification("Emocon — Private copy armed", "Use the focused app’s Copy command within 5 seconds.");
                }
                g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", TRUE));
                return;
            }
            if (strcmp(arg, "snippets") == 0) {
                on_sigusr2_snips(ctx);
            } else if (strncmp(arg, "page:", 5) == 0) {
                const char *p = arg + 5;
                if (strcmp(p, "emoji") == 0 || strcmp(p, "kaomoji") == 0
                    || strcmp(p, "symbols") == 0 || strcmp(p, "gifs") == 0
                    || strcmp(p, "snippets") == 0) {
                    show_and_focus_page(ctx, p, NULL);
                } else {
                    on_sigusr1_toggle(ctx);
                }
            } else if (strncmp(arg, "query:", 6) == 0) {
                const char *rest = arg + 6;
                const char *tab = strchr(rest, '\t');
                if (tab) {
                    char *pg = g_strndup(rest, (gsize)(tab - rest));
                    show_and_focus_page(ctx, pg, tab + 1);
                    g_free(pg);
                } else {
                    show_and_focus_page(ctx, NULL, rest);
                }
            } else if (strcmp(arg, "emoji") == 0 || strcmp(arg, "kaomoji") == 0
                    || strcmp(arg, "symbols") == 0 || strcmp(arg, "gifs") == 0) {
                show_and_focus_page(ctx, arg, NULL);
            } else {
                on_sigusr1_toggle(ctx);
            }
            g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", TRUE));
            return;
        }
        g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", FALSE));
        return;
    }
    g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", FALSE));
}

static const GDBusInterfaceVTable EMOCON_INST_VTABLE = {
    on_instance_dbus_call, NULL, NULL, { 0 }
};

/* Returns false when a live session bus reports another owner already holds EMOCON_INST_BUS. */
static bool register_single_instance_dbus(AppCtx *ctx) {
    if (!ctx || getenv("EMOCON_SELFTEST") || getenv("EMOCON_NO_SINGLE_INSTANCE")) return true;
    GDBusConnection *bus = NULL;
    bool already_owned = false;
    if (g_early_dbus_bus && !g_dbus_connection_is_closed(g_early_dbus_bus)) {
        bus = g_early_dbus_bus;
        g_early_dbus_bus = NULL;
        already_owned = true;
    } else {
        if (g_early_dbus_bus) {
            g_object_unref(g_early_dbus_bus);
            g_early_dbus_bus = NULL;
        }
        bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
        if (!bus) return true;
    }
    GDBusNodeInfo *node = g_dbus_node_info_new_for_xml(EMOCON_INST_XML, NULL);
    if (!node) {
        if (already_owned) {
            GVariant *rel = g_dbus_connection_call_sync(
                bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                "ReleaseName", g_variant_new("(s)", EMOCON_INST_BUS),
                G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 200, NULL, NULL);
            if (rel) g_variant_unref(rel);
        }
        g_object_unref(bus);
        return true;
    }
    ctx->dbus_reg_id = g_dbus_connection_register_object(
        bus, EMOCON_INST_PATH, node->interfaces[0], &EMOCON_INST_VTABLE, ctx, NULL, NULL);
    g_dbus_node_info_unref(node);
    if (!ctx->dbus_reg_id) {
        if (already_owned) {
            GVariant *rel = g_dbus_connection_call_sync(
                bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                "ReleaseName", g_variant_new("(s)", EMOCON_INST_BUS),
                G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 200, NULL, NULL);
            if (rel) g_variant_unref(rel);
        }
        g_object_unref(bus);
        return true;
    }
    if (!already_owned) {
        /* Synchronously claim the session bus name with DBUS_NAME_FLAG_DO_NOT_QUEUE (0x4). */
        GError *err = NULL;
        GVariant *rn = g_dbus_connection_call_sync(
            bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
            "RequestName", g_variant_new("(su)", EMOCON_INST_BUS, (guint32)0x4),
            G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 300, NULL, &err);
        if (err) {
            g_error_free(err);
            g_dbus_connection_unregister_object(bus, ctx->dbus_reg_id);
            ctx->dbus_reg_id = 0;
            g_object_unref(bus);
            return false;
        }
        guint32 reply = 0;
        if (rn) {
            g_variant_get(rn, "(u)", &reply);
            g_variant_unref(rn);
        }
        if (reply != 1 && reply != 4) {
            g_dbus_connection_unregister_object(bus, ctx->dbus_reg_id);
            ctx->dbus_reg_id = 0;
            g_object_unref(bus);
            return false;
        }
    }
    ctx->dbus_bus = bus;
    return true;
}
#endif

uint64_t emocon_host_try_activate_existing(const uint8_t *arg, size_t arg_len) {
#ifdef __linux__
    if (getenv("EMOCON_SELFTEST") || getenv("EMOCON_NO_SINGLE_INSTANCE")) return 0;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!bus) return 0;
    char *raw_s = (arg && arg_len > 0) ? g_strndup((const char *)arg, arg_len) : g_strdup("");
    bool retry = false;
    const char *send_s = raw_s;
    if (strncmp(raw_s, "__retry__:", 10) == 0) {
        retry = true;
        send_s = raw_s + 10;
    }
    int attempts = retry ? 20 : 1;
    gboolean ok = FALSE;
    for (int i = 0; i < attempts; i++) {
        GError *err = NULL;
        GVariant *res = g_dbus_connection_call_sync(
            bus, EMOCON_INST_BUS, EMOCON_INST_PATH, EMOCON_INST_IFACE, "Activate",
            g_variant_new("(s)", send_s), G_VARIANT_TYPE("(b)"),
            G_DBUS_CALL_FLAGS_NO_AUTO_START, !strcmp(send_s, "private_copy") ? 1200 : 350, NULL, &err);
        if (!err && res) {
            g_variant_get(res, "(b)", &ok);
            g_variant_unref(res);
            break;
        }
        bool retryable = false;
        if (err) {
            /* Only retry while cold-starting owner has not registered its D-Bus name/object yet;
             * NEVER retry on timeout (owner may already have processed a toggle!). */
            retryable = g_error_matches(err, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)
                || g_error_matches(err, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER)
                || g_error_matches(err, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_OBJECT)
                || g_error_matches(err, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD);
            g_error_free(err);
        }
        if (!retryable) break;
        if (i + 1 < attempts) g_usleep(50000);
    }
    g_free(raw_s);
    g_object_unref(bus);
    return ok ? 1 : 0;
#elif defined(_WIN32)
    if (getenv("EMOCON_SELFTEST") || getenv("EMOCON_NO_SINGLE_INSTANCE")) return 0;
    char *raw_s = (arg && arg_len > 0) ? g_strndup((const char *)arg, arg_len) : g_strdup("");
    bool retry = false;
    const char *send_s = raw_s;
    if (strncmp(raw_s, "__retry__:", 10) == 0) {
        retry = true;
        send_s = raw_s + 10;
    }
    if (strncmp(send_s, "quit_dir:", 9) == 0) {
        /* Scoped --quit-dir verification is not yet implemented on Windows; never quit an unrelated install. */
        g_free(raw_s);
        return 0;
    }
    bool is_quit = (strcmp(send_s, "__quit__") == 0);
    const wchar_t *ev_name = is_quit ? L"Local\\EmoconQuitEvent" : L"Local\\EmoconWakeEvent";
    int attempts = retry ? 20 : 1;
    HANDLE ev = NULL;
    for (int i = 0; i < attempts; i++) {
        ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, ev_name);
        if (ev) break;
        if (i + 1 < attempts) Sleep(50);
    }
    bool ok = false;
    if (ev) {
        if (!is_quit) {
            HANDLE fm = OpenFileMappingW(FILE_MAP_WRITE, FALSE, L"Local\\EmoconWakePayload");
            if (fm) {
                char *view = (char *)MapViewOfFile(fm, FILE_MAP_WRITE, 0, 0, 1024);
                if (view) {
                    size_t n = strlen(send_s);
                    if (n >= 512) n = 511;
                    if (n > 0) memcpy(view, send_s, n);
                    view[n] = '\0';
                    UnmapViewOfFile(view);
                }
                CloseHandle(fm);
            }
        }
        ok = SetEvent(ev) != 0;
        CloseHandle(ev);
    }
    g_free(raw_s);
    return ok ? 1 : 0;
#else
    (void)arg; (void)arg_len;
    return 0;
#endif
}

/* Returns bitmask: bit 0 = text-input-v3 available, bit 1 = virtual keyboard paste available,
 * bit 2 = legacy bridge Ping() responded without Capabilities() (reload GNOME Shell to verify),
 * bit 3 = ProtocolVersion() >= 2 verified (target-aware bridge),
 * bit 4 = outdated v1 bridge (Capabilities() present but ProtocolVersion() < 2 / absent). */
uint64_t emocon_host_check_bridge_ready(void) {
#ifdef __linux__
    if (!getenv("WAYLAND_DISPLAY")) return 0;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!bus) return 0;
    GError *err = NULL;
    GVariant *caps = g_dbus_connection_call_sync(
        bus, "io.github.reneromero08.Emocon.Bridge",
        "/io/github/reneromero08/Emocon/Bridge",
        "io.github.reneromero08.Emocon.Bridge",
        "Capabilities", NULL, G_VARIANT_TYPE("(bb)"),
        G_DBUS_CALL_FLAGS_NO_AUTO_START, 300, NULL, &err);
    if (!err && caps) {
        gboolean has_im = FALSE, has_seat = FALSE;
        g_variant_get(caps, "(bb)", &has_im, &has_seat);
        g_variant_unref(caps);
        uint64_t bits = (has_im ? 1ULL : 0ULL) | (has_seat ? 2ULL : 0ULL);
        GError *verr = NULL;
        GVariant *pv = g_dbus_connection_call_sync(
            bus, "io.github.reneromero08.Emocon.Bridge",
            "/io/github/reneromero08/Emocon/Bridge",
            "io.github.reneromero08.Emocon.Bridge",
            "ProtocolVersion", NULL, G_VARIANT_TYPE("(u)"),
            G_DBUS_CALL_FLAGS_NO_AUTO_START, 200, NULL, &verr);
        if (!verr && pv) {
            guint32 ver = 0;
            g_variant_get(pv, "(u)", &ver);
            g_variant_unref(pv);
            if (ver >= 2) bits |= 8ULL;
            else bits |= 16ULL;
        } else {
            if (verr) g_error_free(verr);
            bits |= 16ULL;
        }
        g_object_unref(bus);
        return bits;
    }
    if (err) g_error_free(err);
    err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        bus, "io.github.reneromero08.Emocon.Bridge",
        "/io/github/reneromero08/Emocon/Bridge",
        "io.github.reneromero08.Emocon.Bridge",
        "Ping", NULL, G_VARIANT_TYPE("(b)"),
        G_DBUS_CALL_FLAGS_NO_AUTO_START, 300, NULL, &err);
    g_object_unref(bus);
    if (err) {
        g_error_free(err);
        return 0;
    }
    gboolean ok = FALSE;
    if (res) {
        g_variant_get(res, "(b)", &ok);
        g_variant_unref(res);
    }
    /* Legacy Ping() does not prove text-input-v3 or virtual-keyboard availability; report bit 2 only. */
    return ok ? 4ULL : 0ULL;
#else
    return 0;
#endif
}

uint64_t emocon_host_hotkey_status(void) {
    int st = emocon_bridge_hotkey_status();
    return st > 0 ? (uint64_t)st : 0ULL;
}

uint64_t emocon_host_check_ibus_ready(void) {
    return emocon_ibus_probe_readonly() ? 1 : 0;
}

uint64_t emocon_host_check_wayland_vk_ready(void) {
    return emocon_bridge_wayland_vk_ready() ? 1 : 0;
}

uint64_t emocon_host_platform_id(void) {
#ifdef _WIN32
    return 1;
#elif defined(__APPLE__)
    return 2;
#else
    return 0;
#endif
}

typedef struct {
    const uint8_t *data;
    size_t len;
    size_t off;
} EmoconPngMem;

static void emocon_png_read_fn(png_structp png_ptr, png_bytep out, png_size_t count) {
    EmoconPngMem *m = (EmoconPngMem *)png_get_io_ptr(png_ptr);
    if (!m || count > m->len - m->off) {
        png_error(png_ptr, "unexpected EOF");
        return;
    }
    memcpy(out, m->data + m->off, count);
    m->off += count;
}

static void emocon_png_error_fn(png_structp png_ptr, png_const_charp msg) {
    (void)msg;
    longjmp(png_jmpbuf(png_ptr), 1);
}

static void emocon_png_warn_fn(png_structp png_ptr, png_const_charp msg) {
    (void)png_ptr;
    (void)msg;
}

/* Bounded genuine direct-libpng streaming decoder verification (P2-C):
 * verifies signature, chunk CRCs (critical & ancillary), IHDR limits (1..=16384),
 * full zlib/DEFLATE Huffman & stored decompression, exact Adler-32 checksum, and IEND
 * while allocating only a single scanline buffer (bounded memory, zero subprocess/Glycin).
 * Returns packed ((uint64_t)width << 32) | (uint64_t)height on valid decode, or 0 on any failure. */
uint64_t emocon_host_verify_png(const uint8_t *data, size_t len) {
    if (!data || len < 33 || len > (50U * 1024U * 1024U)) return 0;
    if (png_sig_cmp(data, 0, 8) != 0) return 0;

    png_structp png_ptr = png_create_read_struct(
        PNG_LIBPNG_VER_STRING, NULL, emocon_png_error_fn, emocon_png_warn_fn);
    if (!png_ptr) return 0;
    png_infop info_ptr = png_create_info_struct(png_ptr);
    if (!info_ptr) {
        png_destroy_read_struct(&png_ptr, NULL, NULL);
        return 0;
    }

    uint8_t * volatile row_buf = NULL;
    volatile uint64_t packed = 0;

    if (setjmp(png_jmpbuf(png_ptr)) != 0) {
        free(row_buf);
        png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
        return 0;
    }

    png_set_user_limits(png_ptr, 16384U, 16384U);
    png_set_chunk_cache_max(png_ptr, 1000U);
    png_set_chunk_malloc_max(png_ptr, 8U * 1024U * 1024U);
    png_set_crc_action(png_ptr, PNG_CRC_ERROR_QUIT, PNG_CRC_ERROR_QUIT);
#ifdef PNG_BENIGN_ERRORS_SUPPORTED
    png_set_benign_errors(png_ptr, 0);
#endif

    EmoconPngMem mem = { data, len, 0 };
    png_set_read_fn(png_ptr, &mem, emocon_png_read_fn);
    png_read_info(png_ptr, info_ptr);

    png_uint_32 w = png_get_image_width(png_ptr, info_ptr);
    png_uint_32 h = png_get_image_height(png_ptr, info_ptr);
    if (w == 0 || w > 16384U || h == 0 || h > 16384U) {
        png_error(png_ptr, "invalid dimensions");
    }

    int passes = png_set_interlace_handling(png_ptr);
    png_read_update_info(png_ptr, info_ptr);
    size_t rowbytes = png_get_rowbytes(png_ptr, info_ptr);
    if (rowbytes == 0 || rowbytes > (1024U * 1024U)) {
        png_error(png_ptr, "invalid rowbytes");
    }

    row_buf = (uint8_t *)malloc(rowbytes);
    if (!row_buf) {
        png_error(png_ptr, "oom");
    }
    for (int p = 0; p < passes; p++) {
        for (png_uint_32 y = 0; y < h; y++) {
            png_read_row(png_ptr, row_buf, NULL);
        }
    }
    png_read_end(png_ptr, NULL);

    if (mem.off == len) {
        packed = (((uint64_t)w) << 32) | (uint64_t)h;
    }

    free(row_buf);
    png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
    return packed;
}

uint64_t emocon_host_exe_dir(uint8_t *out, size_t out_cap) {
    char *dir = resolve_self_exe_dir();
    if (!dir) return 0;
    size_t len = strlen(dir);
    if (out && len <= out_cap) {
        memcpy(out, dir, len);
    }
    g_free(dir);
    return (uint64_t)len;
}

uint64_t emocon_host_open(
    const uint8_t *css_path, size_t css_path_len,
    const uint8_t *logo_path, size_t logo_path_len,
    const uint8_t *query, size_t query_len,
    const uint8_t *config_kv, size_t config_kv_len)
{
    tighten_config_dir_perms();
#ifdef _WIN32
    /* When double-clicked from Explorer, Windows spawns a dedicated console for us.
     * Detach it so no black CMD window appears behind Emocon, while keeping output in PowerShell/cmd. */
    {
        DWORD pids[2];
        if (GetConsoleProcessList(pids, 2) == 1) {
            FreeConsole();
        }
    }
#endif
#ifdef __linux__
    if (getenv("DISPLAY")) {
        setenv("GDK_BACKEND", "x11", 0);
        unsetenv("EGL_PLATFORM");
    }
#endif
    /* Establish verified GTK application / Wayland app_id / X11 WM_CLASS identity BEFORE adw_init()
     * so GNOME Shell recognizes Emocon strictly by app identity rather than window title. */
    g_set_prgname("io.github.reneromero08.Emocon");
    g_set_application_name("Emocon");
    adw_init();

    AppCtx *ctx = g_new0(AppCtx, 1);
    ctx->css_path = g_strndup((const char *)css_path, css_path_len);
    ctx->logo_path = g_strndup((const char *)logo_path, logo_path_len);
    ctx->initial_query = g_strndup((const char *)query, query_len);
    ctx->running = true;
    g_queue_init(&ctx->cmd_queue);
    snprintf(ctx->page, sizeof(ctx->page), "emoji");
    ctx->clipboard_limit = 50;
    ctx->clipboard_max_bytes = 262144000ULL;
    ctx->clipboard_archive_days = 7;
    ctx->clipboard_archive_delete_days = 30;
    snprintf(ctx->snips_default_tab, sizeof(ctx->snips_default_tab), "last");
    snprintf(ctx->snips_last_cat, sizeof(ctx->snips_last_cat), "Inbox");
    ctx->private_copy_hotkey_enabled = true;
    ctx->snips_categories = g_ptr_array_new_with_free_func(g_free);
    snprintf(ctx->active_cat, sizeof(ctx->active_cat), "%s", EMOJI_CATS[0]);
    ctx->section_widgets = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    ctx->nav_cells = g_ptr_array_new();
    ctx->sel_idx = -1;
    emocon_gif_init(ctx);

    char *kv = g_strndup((const char *)config_kv, config_kv_len);
    emocon_parse_config_kv(ctx, kv);
    if (strcmp(ctx->page, "snippets") == 0) select_default_snips_tab(ctx);
    g_free(kv);
    emocon_sync_cols_for_width(ctx, ctx->panel_w);

    ctx->win = adw_window_new();
    gtk_window_set_title(GTK_WINDOW(ctx->win), "Emocon");
    gtk_window_set_default_size(GTK_WINDOW(ctx->win), ctx->panel_w, ctx->panel_h);
    gtk_widget_set_size_request(ctx->win, 320, 340);
    gtk_window_set_resizable(GTK_WINDOW(ctx->win), TRUE);
    gtk_window_set_decorated(GTK_WINDOW(ctx->win), FALSE);
    gtk_widget_add_css_class(ctx->win, "emocon-root");

    ctx->css_provider = gtk_css_provider_new();
    gtk_css_provider_load_from_path(ctx->css_provider, ctx->css_path);
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(), GTK_STYLE_PROVIDER(ctx->css_provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    GFile *css_file = g_file_new_for_path(ctx->css_path);
    ctx->css_monitor = g_file_monitor_file(css_file, G_FILE_MONITOR_NONE, NULL, NULL);
    if (ctx->css_monitor) g_signal_connect(ctx->css_monitor, "changed", G_CALLBACK(on_css_changed), ctx);
    g_object_unref(css_file);
    emocon_apply_theme(ctx);

    GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(panel, "emocon-panel");
    emocon_gif_attach_drop_target(ctx, panel);
    adw_window_set_content(ADW_WINDOW(ctx->win), panel);

    /* Draggable title row with Emocon SVG logo */
    GtkWidget *handle = gtk_window_handle_new();
    GtkWidget *trow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(trow, 14);
    gtk_widget_set_margin_end(trow, 10);
    gtk_widget_set_margin_top(trow, 10);
    gtk_widget_set_margin_bottom(trow, 4);
    GtkWidget *logo = gtk_image_new_from_file(ctx->logo_path);
    gtk_image_set_pixel_size(GTK_IMAGE(logo), 22);
    gtk_widget_set_halign(logo, GTK_ALIGN_START);
    gtk_widget_set_valign(logo, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(logo, "emocon-logo");
    gtk_box_append(GTK_BOX(trow), logo);
    GtkWidget *title = gtk_label_new("Emocon");
    gtk_widget_add_css_class(title, "emocon-title");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_widget_set_valign(title, GTK_ALIGN_CENTER);
    gtk_widget_set_hexpand(title, TRUE);
    gtk_box_append(GTK_BOX(trow), title);

    ctx->settings_btn = emocon_make_vector_btn("emocon-closebtn", 26, 16, emocon_draw_title_gear, NULL);
    g_signal_connect(ctx->settings_btn, "clicked", G_CALLBACK(on_settings_clicked), ctx);
    gtk_box_append(GTK_BOX(trow), ctx->settings_btn);

    GtkWidget *close_btn = emocon_make_vector_btn("emocon-closebtn", 26, 16, emocon_draw_title_close, NULL);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_close_clicked), ctx);
    gtk_box_append(GTK_BOX(trow), close_btn);
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(handle), trow);
    gtk_box_append(GTK_BOX(panel), handle);

    /* Persistent top bar: Emoji | Kaomoji | Symbols | GIFs | Snips (bold red active, no underline) */
    GtkWidget *tabs = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(tabs, "emocon-tabstrip");
    gtk_widget_set_margin_start(tabs, 8);
    gtk_widget_set_margin_end(tabs, 8);
    gtk_box_set_homogeneous(GTK_BOX(tabs), TRUE);
    const char *pnames[5] = { "emoji", "kaomoji", "symbols", "gifs", "snippets" };
    const char *plabels[5] = { "Emoji", "Kaomoji", "Symbols", "GIFs", "Snips" };
    for (int i = 0; i < 5; i++) {
        GtkWidget *b = gtk_button_new_with_label(plabels[i]);
        gtk_widget_add_css_class(b, "emocon-toptab");
        if (i == 0) gtk_widget_add_css_class(b, "active");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "page", (gpointer)pnames[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_tab_clicked), ctx);
        ctx->tab_btns[i] = b;
        gtk_box_append(GTK_BOX(tabs), b);
    }
    gtk_box_append(GTK_BOX(panel), tabs);

    /* Emoji category bar (16x16 Cairo vector icons, crimson active, no underline) */
    ctx->cat_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(ctx->cat_bar, "emocon-toolstrip");
    gtk_widget_set_margin_start(ctx->cat_bar, 12);
    gtk_widget_set_margin_end(ctx->cat_bar, 12);
    gtk_box_set_homogeneous(GTK_BOX(ctx->cat_bar), TRUE);
    for (int i = 0; i < 6; i++) {
        GtkWidget *b = gtk_button_new();
        gtk_widget_add_css_class(b, "emocon-tab");
        if (i == 0) gtk_widget_add_css_class(b, "active");
        gtk_widget_set_can_focus(b, FALSE);
        gtk_widget_set_tooltip_text(b, EMOJI_CATS[i]);
        GtkWidget *icon = gtk_drawing_area_new();
        gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(icon), 16);
        gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(icon), 16);
        gtk_widget_set_halign(icon, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(icon), emocon_draw_cat_icon, GINT_TO_POINTER(i), NULL);
        gtk_button_set_child(GTK_BUTTON(b), icon);
        g_object_set_data(G_OBJECT(b), "cat", (gpointer)EMOJI_CATS[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_cat_clicked), ctx);
        ctx->cat_btns[i] = b;
        gtk_box_append(GTK_BOX(ctx->cat_bar), b);
    }
    gtk_box_append(GTK_BOX(panel), ctx->cat_bar);

    /* Fixed controls flank the expanding category strip. */
    ctx->chip_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(ctx->chip_bar, "emocon-toolstrip");
    gtk_widget_set_margin_start(ctx->chip_bar, 10);
    gtk_widget_set_margin_end(ctx->chip_bar, 10);
    GtkWidget *c_left = emocon_make_vector_btn("emocon-scrollbtn", 24, 12, emocon_draw_chevron, GINT_TO_POINTER(-1));
    g_signal_connect(c_left, "clicked", G_CALLBACK(on_chip_scroll_left), ctx);
    gtk_box_append(GTK_BOX(ctx->chip_bar), c_left);

    ctx->chip_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(ctx->chip_scroll), GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(ctx->chip_scroll), FALSE);
    gtk_widget_set_hexpand(ctx->chip_scroll, TRUE);
    ctx->chip_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(ctx->chip_scroll), ctx->chip_box);
    gtk_box_append(GTK_BOX(ctx->chip_bar), ctx->chip_scroll);
    ctx->snips_strip = g_object_new(snips_strip_get_type(), NULL);
    gtk_widget_set_visible(ctx->snips_strip, FALSE);
    gtk_box_append(GTK_BOX(ctx->chip_bar), ctx->snips_strip);

    GtkWidget *c_right = emocon_make_vector_btn("emocon-scrollbtn", 24, 12, emocon_draw_chevron, GINT_TO_POINTER(1));
    g_signal_connect(c_right, "clicked", G_CALLBACK(on_chip_scroll_right), ctx);
    gtk_box_append(GTK_BOX(ctx->chip_bar), c_right);

    GtkWidget *add = emocon_make_vector_btn("emocon-chip-add", 22, 10, emocon_draw_chip_plus, NULL);
    gtk_widget_set_tooltip_text(add, "Create new Snips tab");
    g_signal_connect(add, "clicked", G_CALLBACK(on_add_chip), ctx);
    g_object_bind_property(ctx->snips_strip, "visible", add, "visible", G_BINDING_SYNC_CREATE);
    gtk_box_append(GTK_BOX(ctx->chip_bar), add);

    GtkEventController *chip_wheel = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    gtk_event_controller_set_propagation_phase(chip_wheel, GTK_PHASE_CAPTURE);
    g_signal_connect(chip_wheel, "scroll", G_CALLBACK(on_chip_wheel_scroll), ctx);
    gtk_widget_add_controller(ctx->chip_bar, chip_wheel);
    gtk_widget_set_visible(ctx->chip_bar, FALSE);
    gtk_box_append(GTK_BOX(panel), ctx->chip_bar);

    /* Search entry */
    ctx->search_entry = gtk_entry_new();
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_PRIMARY, "edit-find-symbolic");
    gtk_entry_set_icon_activatable(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_PRIMARY, FALSE);
    gtk_entry_set_icon_activatable(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_SECONDARY, TRUE);
    gtk_widget_add_css_class(ctx->search_entry, "emocon-search");
    gtk_widget_set_margin_start(ctx->search_entry, 14);
    gtk_widget_set_margin_end(ctx->search_entry, 14);
    gtk_widget_set_margin_top(ctx->search_entry, 8);
    gtk_widget_set_margin_bottom(ctx->search_entry, 4);
    gtk_widget_set_size_request(ctx->search_entry, -1, 34);
    g_signal_connect(ctx->search_entry, "changed", G_CALLBACK(on_search_changed), ctx);
    g_signal_connect(ctx->search_entry, "icon-press", G_CALLBACK(on_search_icon_press), ctx);
    GtkGesture *sc = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(sc), GTK_PHASE_CAPTURE);
    g_signal_connect(sc, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(ctx->search_entry, GTK_EVENT_CONTROLLER(sc));
    gtk_box_append(GTK_BOX(panel), ctx->search_entry);

    /* Skin tone strip */
    ctx->tone_bar = emocon_make_tone_strip(ctx, ctx->tone_areas);
    gtk_widget_set_visible(ctx->tone_bar, FALSE);
    gtk_box_append(GTK_BOX(panel), ctx->tone_bar);

    /* Main stack (content + settings) */
    ctx->stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(ctx->stack), GTK_STACK_TRANSITION_TYPE_NONE);
    gtk_stack_set_hhomogeneous(GTK_STACK(ctx->stack), FALSE);
    gtk_stack_set_vhomogeneous(GTK_STACK(ctx->stack), FALSE);
    gtk_widget_set_vexpand(ctx->stack, TRUE);
    ctx->scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(ctx->scroll), GTK_POLICY_EXTERNAL, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(ctx->scroll), FALSE);
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(ctx->scroll), 280);
    gtk_widget_add_css_class(ctx->scroll, "emocon-scroll");
    ctx->content_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_margin_bottom(ctx->content_box, 20);
    /* Single shared right-click + hover delegators (replaces thousands of per-cell controllers) */
    GtkGesture *grid_rc = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(grid_rc), 3);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(grid_rc), GTK_PHASE_CAPTURE);
    g_signal_connect(grid_rc, "pressed", G_CALLBACK(on_content_right_click), ctx);
    gtk_widget_add_controller(ctx->content_box, GTK_EVENT_CONTROLLER(grid_rc));
    GtkEventController *grid_mot = gtk_event_controller_motion_new();
    g_signal_connect(grid_mot, "motion", G_CALLBACK(on_content_motion), ctx);
    g_signal_connect(grid_mot, "leave", G_CALLBACK(on_content_leave), ctx);
    gtk_widget_add_controller(ctx->content_box, grid_mot);
    ctx->recents_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    ctx->main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(ctx->content_box), ctx->recents_box);
    gtk_box_append(GTK_BOX(ctx->content_box), ctx->main_box);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(ctx->scroll), ctx->content_box);
    {
        GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
        if (vadj) {
            g_signal_connect(vadj, "value-changed", G_CALLBACK(on_scroll_adj_changed), ctx);
            g_signal_connect(vadj, "changed", G_CALLBACK(on_scroll_adj_changed), ctx);
        }
    }

    /* Settings & Shortcuts view is lazy-built on first open (saves ~115 widgets at startup!) */
    gtk_stack_add_named(GTK_STACK(ctx->stack), emocon_wrap_with_thin_scrollbar(ctx, ctx->scroll), "main");
    gtk_box_append(GTK_BOX(panel), ctx->stack);

    /* Docked Action Sheet */
    ctx->sheet_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(ctx->sheet_revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP);
    gtk_revealer_set_transition_duration(GTK_REVEALER(ctx->sheet_revealer), 120);
    ctx->sheet_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(ctx->sheet_card, "emocon-sheet");
    gtk_revealer_set_child(GTK_REVEALER(ctx->sheet_revealer), ctx->sheet_card);
    gtk_box_append(GTK_BOX(panel), ctx->sheet_revealer);

    /* Footer + corner resize grip */
    GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(footer, "emocon-footer");
    const char *init_footer = "Ctrl+Arrows to move · Enter to pick · Right-click for more";
    if (ctx->config_read_only && ctx->config_recovery_msg && ctx->config_recovery_msg[0]) {
        init_footer = ctx->config_recovery_msg;
    } else if (ctx->clip_index_damaged && ctx->gif_index_damaged) {
        init_footer = "Clipboard & GIF indexes need repair (existing files are safe). Rebuild in Settings → System.";
    } else if (ctx->clip_index_damaged) {
        init_footer = "Clipboard history is paused because its index needs repair. Your existing copies are safe. Rebuild in Settings → System.";
    } else if (ctx->gif_index_damaged) {
        init_footer = "GIF Vault index needs repair. Your saved GIFs are safe. Rebuild in Settings → System.";
    }
#ifdef __linux__
    else if (ctx->gnome_login_tip_ok && !ctx->gnome_login_tip_seen && !ctx->config_read_only) {
        init_footer = "Log out & back in once for GNOME auto-paste (IBus/Ctrl+V works now)";
        ctx->gnome_login_tip_seen = true;
        emocon_set_setting(ctx, "gnome_login_tip_seen", "1");
    }
#endif
    ctx->footer_label = gtk_label_new(init_footer);
    gtk_widget_add_css_class(ctx->footer_label, "emocon-footer-label");
    gtk_label_set_xalign(GTK_LABEL(ctx->footer_label), 0.0f);
    gtk_widget_set_hexpand(ctx->footer_label, TRUE);
    gtk_label_set_ellipsize(GTK_LABEL(ctx->footer_label), PANGO_ELLIPSIZE_END);
    /* Selection text can include a full snippet title. Use the available
     * footer space without growing the window's natural width. */
    gtk_label_set_max_width_chars(GTK_LABEL(ctx->footer_label), 1);
    gtk_box_append(GTK_BOX(footer), ctx->footer_label);

    GtkWidget *grip = gtk_drawing_area_new();
    gtk_widget_add_css_class(grip, "emocon-resize-grip");
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(grip), 14);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(grip), 14);
    gtk_widget_set_valign(grip, GTK_ALIGN_END);
    gtk_widget_set_cursor_from_name(grip, "se-resize");
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(grip), emocon_draw_resize_grip, NULL, NULL);
    GtkGesture *gc = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gc), 1);
    g_signal_connect(gc, "pressed", G_CALLBACK(on_grip_pressed), ctx);
    gtk_widget_add_controller(grip, GTK_EVENT_CONTROLLER(gc));
    gtk_box_append(GTK_BOX(footer), grip);
    gtk_box_append(GTK_BOX(panel), footer);

    GtkEventController *key_ctrl = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(key_ctrl, GTK_PHASE_CAPTURE);
    g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(on_key_pressed), ctx);
    gtk_widget_add_controller(ctx->win, key_ctrl);

    g_signal_connect(ctx->win, "realize", G_CALLBACK(emocon_on_window_realize), ctx);
    g_signal_connect(ctx->win, "map", G_CALLBACK(emocon_on_window_map), ctx);
    g_signal_connect(ctx->win, "close-request", G_CALLBACK(emocon_on_window_close_request), ctx);
    if (!(ctx->start_hidden && ctx->keep_in_background)) {
        ctx->tick_id = g_timeout_add(120, emocon_on_window_tick, ctx);
    }
    emocon_ibus_set_fail_cb(on_ibus_commit_failed, ctx);
#ifdef __linux__
    ctx->sigusr1_id = g_unix_signal_add(SIGUSR1, on_sigusr1_toggle, ctx);
    ctx->sigusr2_id = g_unix_signal_add(SIGUSR2, on_sigusr2_snips, ctx);
    if (!register_single_instance_dbus(ctx)) {
        emocon_host_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }
#elif defined(_WIN32)
    start_win32_ipc_listener(ctx);
#endif
    {
        GdkDisplay *disp = gdk_display_get_default();
        GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
        if (cb && !emocon_delivery_disabled_for_test()) {
            g_signal_connect(cb, "changed", G_CALLBACK(on_clipboard_changed), ctx);
        }
    }

    if (ctx->initial_query && ctx->initial_query[0]) {
        gtk_editable_set_text(GTK_EDITABLE(ctx->search_entry), ctx->initial_query);
        if (ctx->search_debounce_id) {
            g_source_remove(ctx->search_debounce_id);
            ctx->search_debounce_id = 0;
        }
    }
    if (strcmp(ctx->page, "emoji") != 0) {
        gtk_widget_set_visible(ctx->cat_bar, FALSE);
        gtk_widget_set_visible(ctx->chip_bar, TRUE);
        gtk_widget_set_visible(ctx->tone_bar, FALSE);
        emocon_request_chips(ctx, ctx->page);
    }
    emocon_update_tab_indicators(ctx);
    if (ctx->start_hidden && ctx->keep_in_background) {
        ctx->search_active = false;
        ctx->esc_cleared_search = false;
        ctx->view_needs_reload = true;
#ifdef _WIN32
        /* Register Win+Shift+. global hotkey right away even while starting hidden */
        emocon_ibus_init();
#endif
        gtk_widget_set_visible(ctx->win, FALSE);
    } else {
        emocon_request_view(ctx, false);
        ctx->search_active = true;
        ctx->esc_cleared_search = false;
        gtk_window_present(GTK_WINDOW(ctx->win));
        gtk_widget_grab_focus(ctx->search_entry);
        gtk_editable_select_region(GTK_EDITABLE(ctx->search_entry), 0, -1);
    }
    return (uint64_t)(uintptr_t)ctx;
}

int32_t emocon_host_pump(uint64_t handle) {
    AppCtx *ctx = (AppCtx *)(uintptr_t)handle;
    if (!ctx) return 0;
    if (!g_queue_is_empty(&ctx->cmd_queue)) return 1;
    if (!ctx->running) return 0;
    g_main_context_iteration(NULL, TRUE);
    if (!g_queue_is_empty(&ctx->cmd_queue)) return 1;
    return ctx->running ? 1 : 0;
}

uint64_t emocon_host_next_cmd_len(uint64_t handle) {
    AppCtx *ctx = (AppCtx *)(uintptr_t)handle;
    if (!ctx || g_queue_is_empty(&ctx->cmd_queue)) return 0;
    const char *s = (const char *)g_queue_peek_head(&ctx->cmd_queue);
    return s ? (uint64_t)strlen(s) : 0;
}

uint64_t emocon_host_take_cmd(uint64_t handle, uint8_t *out, size_t cap) {
    AppCtx *ctx = (AppCtx *)(uintptr_t)handle;
    /* Consume AT MOST ONE queued entry per invocation so rejecting an oversized command
     * never drains or mis-sizes subsequent legitimate commands queued behind it! */
    if (!ctx || g_queue_is_empty(&ctx->cmd_queue)) return 0;
    char *s = (char *)g_queue_pop_head(&ctx->cmd_queue);
    if (!s) return 0;
    bool snip_read = ctx->snip_read_cmd == s;
    if (snip_read) ctx->snip_read_cmd = NULL;
    size_t len = strlen(s);
    if (len > cap || len > EMOCON_MAX_CMD_BYTES) {
        if (snip_read) emocon_cancel_snip_request(ctx);
        /* NEVER silently truncate any command (especially persistence or tracked GIF commands)! */
        if (g_str_has_prefix(s, "GIF_IMPORT_AND_PICK\t")) {
            const char *p = s + strlen("GIF_IMPORT_AND_PICK\t");
            const char *tab = strchr(p, '\t');
            char *id_s = tab ? g_strndup(p, (gsize)(tab - p)) : g_strdup(p);
            uint64_t req_id = 0;
            if (id_s && id_s[0] >= '1' && id_s[0] <= '9') {
                errno = 0;
                char *ep = NULL;
                unsigned long long v = strtoull(id_s, &ep, 10);
                if (errno == 0 && ep && *ep == '\0' && v > 0) req_id = (uint64_t)v;
            }
            g_free(id_s);
            if (req_id > 0) emocon_gif_take_dl_target(ctx, req_id, NULL, NULL);
            if (ctx->footer_label) {
                gtk_label_set_text(GTK_LABEL(ctx->footer_label), "GIF command exceeded transport limit and was canceled");
            }
        } else if (g_str_has_prefix(s, "ADDSNIP\t") || g_str_has_prefix(s, "ADD\t")) {
            if (ctx->footer_label) {
                gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Snippet is too large to save (max 1 MB). Your draft is still here.");
            }
        } else if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Command exceeded transport limit and was rejected");
        }
        g_free(s);
        return 0;
    }
    memcpy(out, s, len);
    g_free(s);
    return (uint64_t)len;
}

static uint64_t parse_strict_req_id(const char *s) {
    /* Canonical positive unsigned 64-bit decimal only: no sign, whitespace, leading zeros, or overflow. */
    if (!s || *s < '1' || *s > '9') return 0;
    for (const char *p = s; *p; p++) {
        if (*p < '0' || *p > '9') return 0;
    }
    errno = 0;
    char *endp = NULL;
    unsigned long long v = strtoull(s, &endp, 10);
    if (errno == ERANGE || !endp || *endp != '\0' || v == 0) return 0;
    return (uint64_t)v;
}

static bool parse_strict_bool01(const char *s, bool *out) {
    if (!s || !out) return false;
    if (s[0] == '0' && s[1] == '\0') { *out = false; return true; }
    if (s[0] == '1' && s[1] == '\0') { *out = true; return true; }
    return false;
}

static char **split_snips_fields(const char *payload) {
    char **fields = g_strsplit(payload, "\t", -1);
    for (int i = 0; fields[i]; i++) {
        char *raw = fields[i];
        fields[i] = emocon_unescape_tsv(raw);
        g_free(raw);
    }
    return fields;
}

static void apply_template_info(AppCtx *ctx, char **fields, int count) {
    const char *title = fields[0];
    if (g_strcmp0(ctx->template_pending_title, title) != 0 || ctx->sheet_is_template) return;
    bool builtins = strcmp(fields[1], "1") == 0;
    bool needs_clip = strcmp(fields[2], "1") == 0;
    bool close = ctx->template_pending_should_close;
    bool strip = ctx->template_pending_strip_md;
    if (count > 3) {
        emocon_open_template_sheet(ctx, title, needs_clip, fields + 3, count - 3, close, strip);
        return;
    }
    if (!builtins) {
        for (guint i = 0; ctx->nav_cells && i < ctx->nav_cells->len; i++) {
            GtkWidget *cell = g_ptr_array_index(ctx->nav_cells, i);
            CellData *cd = g_object_get_data(G_OBJECT(cell), "cell_data");
            if (cd && strcmp(cd->kind, "snippet") == 0 && strcmp(cd->val_id, title) == 0) {
                emocon_cancel_snip_request(ctx);
                pick_plain_snip(ctx, title, cd->chars, close, strip);
                return;
            }
        }
    }
    /* Expansion also returns literal text if the view changed during inspection. */
    emocon_request_snip_expand_and_deliver(ctx, title, needs_clip, "", close, strip);
}

void emocon_host_apply_response(
    uint64_t handle,
    const uint8_t *kind_b, size_t kind_len,
    const uint8_t *payload_b, size_t payload_len)
{
    AppCtx *ctx = (AppCtx *)(uintptr_t)handle;
    if (!ctx || !ctx->running || !kind_b || !kind_len || (!payload_b && payload_len)) return;
    char kind[32];
    size_t kl = kind_len < sizeof(kind) - 1 ? kind_len : sizeof(kind) - 1;
    memcpy(kind, kind_b, kl);
    kind[kl] = '\0';
    char *buf = payload_len ? g_strndup((const char *)payload_b, payload_len) : g_strdup("");

    if (strcmp(kind, "VIEW") == 0) apply_view_buf(ctx, buf, false);
    else if (strcmp(kind, "VIEW_KEEP") == 0) apply_view_buf(ctx, buf, true);
    else if (strcmp(kind, "RECENTS") == 0) apply_recents_buf(ctx, buf);
    else if (strcmp(kind, "CHIPS") == 0) apply_chips_buf(ctx, buf);
    else if (strcmp(kind, "INFO") == 0) emocon_populate_item_sheet(ctx, buf);
    else if (strcmp(kind, "PIN") == 0) emocon_on_sheet_pin_result(ctx, buf[0] == '1');
    else if (strcmp(kind, "STATUS") == 0) {
        if (ctx->footer_label && buf[0]) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), buf);
            const char *refresh = g_queue_peek_tail(&ctx->cmd_queue);
            if (refresh && g_str_has_prefix(refresh, "VIEW\tsnippets\t"))
                g_object_set_data_full(G_OBJECT(ctx->footer_label), "after-refresh", g_strdup(buf), g_free);
        }
    }
    else if (strcmp(kind, "SNIP_CAT_OK") == 0) {
        char *cat = emocon_unescape_tsv(buf);
        emocon_dismiss_action_sheet(ctx);
        if (*cat) {
            g_strlcpy(ctx->active_cat, cat, sizeof(ctx->active_cat));
            emocon_utf8_truncate(ctx->active_cat, sizeof(ctx->active_cat) - 1);
            emocon_remember_snips_tab(ctx, cat);
        }
        g_free(cat);
        emocon_request_chips(ctx, ctx->page);
        emocon_request_view(ctx, false);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Tab updated ✓");
    }
    else if (strcmp(kind, "SNIP_BODY") == 0 || strcmp(kind, "CLIP_BODY") == 0
             || strcmp(kind, "EDITOR_SAVED") == 0 || strcmp(kind, "TEMPLATE_INFO") == 0) {
        char **f = split_snips_fields(buf);
        int n = (int)g_strv_length(f);
        if (strcmp(kind, "SNIP_BODY") == 0 || strcmp(kind, "CLIP_BODY") == 0) {
            bool snippet = strcmp(kind, "SNIP_BODY") == 0;
            bool preview = ctx->pending_body_preview;
            g_autofree char *source = g_strdup(ctx->pending_body_kind);
            if (*source && snippet == (strcmp(source, "snippet") == 0) && !ctx->in_editor && !ctx->in_settings) {
                emocon_cancel_snip_request(ctx);
                if (n != (snippet ? 4 : 3)) {
                    if (ctx->footer_label) gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Incomplete Snips response");
                } else if (preview) {
                    emocon_open_quicklook_sheet(ctx, source, f[0], snippet ? f[0] : f[1], f[n-1], false);
                } else if (snippet) {
                    emocon_open_snip_editor(ctx, f[0], f[0], f[1], f[2], f[3]);
                } else {
                    emocon_open_snip_editor(ctx, NULL, f[1], emocon_new_snip_category(ctx), "", f[2]);
                }
            }
        } else if (strcmp(kind, "EDITOR_SAVED") == 0 && n == 2) {
            emocon_on_editor_saved(ctx, f[0], f[1]);
        } else if (strcmp(kind, "TEMPLATE_INFO") == 0 && n >= 3) {
            apply_template_info(ctx, f, n);
        } else {
            emocon_cancel_snip_request(ctx);
            if (ctx->footer_label) gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Incomplete Snips response");
        }
        g_strfreev(f);
    }
    else if (strcmp(kind, "EDITOR_ERR") == 0) {
        emocon_on_editor_error(ctx, buf);
    }
    else if (strcmp(kind, "SNIP_EXPANDED") == 0) {
        if (ctx->template_pending_title && !ctx->sheet_is_template && !ctx->template_cancel) {
            g_autofree char *expanded = emocon_unescape_tsv(buf);
            g_autofree char *title = emocon_escape_tsv(ctx->template_pending_title);
            bool close = ctx->template_pending_should_close;
            emocon_cancel_snip_request(ctx);
            if (*expanded && ctx->win && gtk_widget_get_visible(ctx->win)) {
                emocon_queue_cmdf(ctx, "RECENT\tsnippet\t%s", title);
                deliver_expanded_text(ctx, expanded, close);
            }
        }
    }
    else if (strcmp(kind, "ARCHIVE_OK") == 0) {
        emocon_request_chips(ctx, ctx->page);
        emocon_request_view(ctx, true);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), buf);
    }
    else if (strcmp(kind, "SNIP_CAT_ERR") == 0 || strcmp(kind, "ARCHIVE_ERR") == 0
             || strcmp(kind, "TEMPLATE_ERR") == 0 || strcmp(kind, "SNIP_EXPAND_ERR") == 0
             || strcmp(kind, "SNIP_BODY_ERR") == 0 || strcmp(kind, "CLIP_BODY_ERR") == 0) {
        if (strcmp(kind, "SNIP_CAT_ERR") && strcmp(kind, "ARCHIVE_ERR")) emocon_cancel_snip_request(ctx);
        if (ctx->footer_label) gtk_label_set_text(GTK_LABEL(ctx->footer_label), buf);
    }
    else if (strcmp(kind, "SNIP_UPDATED") == 0) {
        if (ctx->footer_label && buf[0]) gtk_label_set_text(GTK_LABEL(ctx->footer_label), buf);
        if (strcmp(ctx->page, "snippets") == 0 && !ctx->in_settings && !ctx->in_shortcuts) {
            emocon_request_view(ctx, true);
        }
    }
    else if (strcmp(kind, "SHEET_SAVED") == 0) {
        char *tab = strchr(buf, '\t');
        const char *pg = "";
        const char *msg = buf;
        if (tab) {
            *tab = '\0';
            pg = buf;
            msg = tab + 1;
        }
        emocon_dismiss_action_sheet(ctx);
        if (pg[0] && !strcmp(ctx->page, pg)) emocon_request_chips(ctx, pg);
        emocon_request_view(ctx, !strcmp(pg, "snippets"));
        if (ctx->footer_label && msg[0]) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
            /* Card selection during VIEW would otherwise immediately hide
             * partial-save and durability warnings from a drag. */
            g_object_set_data_full(G_OBJECT(ctx->footer_label), "after-refresh", g_strdup(msg), g_free);
        }
    }
    else if (strcmp(kind, "SHEET_SAVE_ERR") == 0) {
        /* Keep the action sheet open so the user's draft stays intact for correction! */
        if (ctx->footer_label && buf[0]) gtk_label_set_text(GTK_LABEL(ctx->footer_label), buf);
    }
    else if (strcmp(kind, "CLIP_DELIVER") == 0) deliver_clip_file(ctx, buf);
    else if (strcmp(kind, "TEXT_DELIVER") == 0) deliver_text_payload(ctx, buf);
    else if (strcmp(kind, "CLIP_DELIVER_IMG") == 0) {
        const char *tab = strchr(buf, '\t');
        if (tab) deliver_clip_image(ctx, tab + 1, buf[0] == '1');
        else deliver_clip_image(ctx, buf, ctx->close_on_pick);
    }
    else if (strcmp(kind, "GIF_DELIVER_FILE") == 0) {
        char *t1 = strchr(buf, '\t');
        if (t1) {
            char *t2 = strchr(t1 + 1, '\t');
            if (t2) {
                emocon_deliver_gif_file(ctx, t2 + 1, buf[0] == '1', t1[1] == '1');
            }
        }
    }
    else if (strcmp(kind, "GIF_DELIVER_FILE_TRACKED") == 0) {
        /* Format: <req_id>\t<close>\t<restore>\t<path> — validate ALL header fields BEFORE
         * consuming req_id so malformed headers never silently drop or misroute a live request,
         * and preserve literal tabs inside the final <path> payload! */
        char *t1 = strchr(buf, '\t');
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        char *t3 = t2 ? strchr(t2 + 1, '\t') : NULL;
        if (t1 && t2 && t3) {
            *t1 = '\0';
            *t2 = '\0';
            *t3 = '\0';
            uint64_t req_id = parse_strict_req_id(buf);
            bool close_flag = false, restore_flag = false;
            const char *path = t3 + 1;
            if (req_id > 0
                && parse_strict_bool01(t1 + 1, &close_flag)
                && parse_strict_bool01(t2 + 1, &restore_flag)
                && path[0] != '\0') {
                uint64_t dl_tok = 0, dl_gen = 0;
                if (emocon_gif_take_dl_target(ctx, req_id, &dl_tok, &dl_gen)
                    && dl_gen == ctx->show_generation
                    && ctx->win && gtk_widget_get_visible(ctx->win)) {
                    emocon_deliver_gif_file_for_target(ctx, path, close_flag, restore_flag, true, dl_tok);
                }
            }
        }
    }
    else if (strcmp(kind, "GIF_DELIVER_URL") == 0) {
        char *t1 = strchr(buf, '\t');
        if (t1 && ctx->win && gtk_widget_get_visible(ctx->win)) {
            emocon_deliver_text(ctx, t1 + 1, buf[0] == '1');
        }
    }
    else if (strcmp(kind, "GIF_DELIVER_URL_TRACKED") == 0) {
        /* Format: <req_id>\t<close>\t<url> — validate ALL header fields BEFORE consuming req_id,
         * preserving literal tabs in the final <url> payload! */
        char *t1 = strchr(buf, '\t');
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t1 && t2) {
            *t1 = '\0';
            *t2 = '\0';
            uint64_t req_id = parse_strict_req_id(buf);
            bool close_flag = false;
            const char *url = t2 + 1;
            if (req_id > 0
                && parse_strict_bool01(t1 + 1, &close_flag)
                && url[0] != '\0') {
                uint64_t dl_tok = 0, dl_gen = 0;
                if (emocon_gif_take_dl_target(ctx, req_id, &dl_tok, &dl_gen)
                    && dl_gen == ctx->show_generation
                    && ctx->win && gtk_widget_get_visible(ctx->win)) {
                    emocon_deliver_text_for_target(ctx, url, close_flag, true, dl_tok);
                }
            }
        }
    }
    else if (strcmp(kind, "GIF_IMPORT_FAIL") == 0) {
        char *t1 = strchr(buf, '\t');
        if (t1) {
            *t1 = '\0';
            uint64_t req_id = parse_strict_req_id(buf);
            if (req_id > 0) {
                emocon_gif_take_dl_target(ctx, req_id, NULL, NULL);
            }
            if (ctx->footer_label) {
                gtk_label_set_text(GTK_LABEL(ctx->footer_label), t1 + 1);
            }
        }
    }
    else if (strcmp(kind, "GIF_HTTP_SEARCH") == 0) {
        char *f[7] = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
        char *p = buf;
        int fi = 0;
        while (fi < 7 && p) {
            f[fi++] = p;
            char *tb = strchr(p, '\t');
            if (tb) { *tb = '\0'; p = tb + 1; }
            else p = NULL;
        }
        if (fi >= 4 && f[0] && f[3]) {
            uint64_t seq = (uint64_t)strtoull(f[1], NULL, 10);
            bool app = (f[2][0] == '1');
            char *uq = (fi >= 5 && f[4]) ? emocon_unescape_tsv(f[4]) : g_strdup("");
            char *uc = (fi >= 6 && f[5]) ? emocon_unescape_tsv(f[5]) : g_strdup("");
            uint64_t cgen = (fi >= 7 && f[6]) ? (uint64_t)strtoull(f[6], NULL, 10) : 0;
            emocon_gif_http_search(ctx, f[0], seq, app, f[3], uq, uc, cgen);
            g_free(uq);
            g_free(uc);
        } else if (fi == 2 && f[0] && f[1]) {
            emocon_gif_http_search(ctx, f[0], 0, false, f[1], "", "", 0);
        }
    }
    else if (strcmp(kind, "GIF_ONLINE_RESULTS") == 0) {
        emocon_gif_apply_online_results(ctx, buf);
    }
    else if (strcmp(kind, "GIF_AUTO_DL") == 0) {
        char *t1 = strchr(buf, '\t');
        if (t1) *t1 = '\0';
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t2) *t2 = '\0';
        char *url = emocon_unescape_tsv(buf);
        char *alt = t1 ? emocon_unescape_tsv(t1 + 1) : g_strdup("");
        GdkTexture *fallback_tex = t2 ? take_clip_html_fallback(ctx, t2 + 1) : NULL;
        gint64 now_us = g_get_monotonic_time();
        bool recent_dup = ctx->last_auto_gif_url && strcmp(ctx->last_auto_gif_url, url) == 0
            && (now_us - ctx->last_auto_gif_us) < (3 * G_USEC_PER_SEC);
        if (url && url[0] && !recent_dup) {
            g_free(ctx->last_auto_gif_url);
            ctx->last_auto_gif_url = g_strdup(url);
            ctx->last_auto_gif_us = now_us;
            char tags_buf[300];
            if (ctx->query[0]) snprintf(tags_buf, sizeof(tags_buf), "clipboard, %s", ctx->query);
            else snprintf(tags_buf, sizeof(tags_buf), "clipboard");
            emocon_gif_download_url_with_fallback(ctx, url, alt, "Clipboard", tags_buf, fallback_tex);
        }
        if (fallback_tex) g_object_unref(fallback_tex);
        g_free(url);
        g_free(alt);
    }
    else if (strcmp(kind, "GIF_IMPORT_OK") == 0) {
        char *t1 = strchr(buf, '\t');
        if (t1) *t1 = '\0';
        GdkTexture *drop_tex = take_clip_html_fallback(ctx, buf);
        if (drop_tex) g_object_unref(drop_tex);
        if (t1 && t1[1] && ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), t1 + 1);
        }
    }
    else if (strcmp(kind, "CLIP_FALLBACK_IMG") == 0) {
        GdkTexture *fallback_tex = take_clip_html_fallback(ctx, buf);
        if (fallback_tex) {
            emocon_save_clipboard_texture(ctx, fallback_tex);
            g_object_unref(fallback_tex);
        }
        /* Never re-read a newer (possibly private) clipboard for an old fallback. */
    }
    else if (strcmp(kind, "OPEN_EDITOR") == 0) {
        char *t1 = strchr(buf, '\t');
        if (t1) {
            *t1 = '\0';
            char *t2 = strchr(t1 + 1, '\t');
            if (t2) {
                *t2 = '\0';
                const char *ekind = buf;
                const char *path = t2 + 1;
                if (strcmp(ekind, "clip") == 0) {
                    emocon_open_in_editor(ctx, path, true, t1 + 1);
                } else if (strcmp(ekind, "snippet") == 0) {
                    char *ut = emocon_unescape_tsv(t1 + 1);
                    emocon_open_in_editor(ctx, path, false, ut);
                    g_free(ut);
                } else {
                    emocon_open_in_editor(ctx, path, false, NULL);
                }
            }
        }
    }
    else if (strcmp(kind, "EDIT_WATCH_ID") == 0) {
        if (ctx->edit_is_clip && buf[0]) {
            g_free(ctx->edit_watch_key);
            ctx->edit_watch_key = g_strdup(buf);
        }
        if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Clipboard item updated ✓");
        }
        if (strcmp(ctx->page, "snippets") == 0 && !ctx->in_settings && !ctx->in_shortcuts) {
            emocon_request_view(ctx, true);
        }
    }
    else if (strcmp(kind, "PLACE_DESC") == 0) {
        snprintf(ctx->placement_desc, sizeof(ctx->placement_desc), "%s", buf);
        if (ctx->place_desc_label) {
            gtk_label_set_text(GTK_LABEL(ctx->place_desc_label), ctx->placement_desc);
        }
    }
    else if (strcmp(kind, "HOTKEY_STATE") == 0) {
        char *t1 = strchr(buf, '\t');
        bool main_b = (buf[0] == '1');
        bool snips_b = t1 ? (t1[1] == '1') : ctx->snips_hotkey_enabled;
        emocon_apply_hotkey_state(ctx, main_b, snips_b, NULL);
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t2) emocon_settings_sync_private_copy_hotkey(ctx, t2[1] == '1');
    }
    else if (strcmp(kind, "PRIVATE_COPY_HOTKEY_STATUS") == 0) {
        char *tab = strchr(buf, '\t');
        emocon_settings_sync_private_copy_hotkey(ctx, buf[0] == '1');
        g_autofree char *msg = tab ? emocon_unescape_tsv(tab + 1) : NULL;
        if (msg && ctx->footer_label) gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
    }
    else if (strcmp(kind, "HOTKEY_STATUS") == 0) {
        char *t1 = strchr(buf, '\t');
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t1 && t2) {
            *t1 = '\0';
            *t2 = '\0';
            emocon_apply_hotkey_state(ctx, buf[0] == '1', t1[1] == '1', t2 + 1);
        } else if (t1) {
            *t1 = '\0';
            emocon_apply_hotkey_state(ctx, buf[0] == '1', ctx->snips_hotkey_enabled, t1 + 1);
        } else {
            emocon_apply_hotkey_state(ctx, buf[0] == '1', ctx->snips_hotkey_enabled, NULL);
        }
    }
    else if (strcmp(kind, "AUTOSTART_STATE") == 0) {
        emocon_apply_autostart_state(ctx, buf[0] == '1', -1, NULL);
    }
    else if (strcmp(kind, "AUTOSTART_STATUS") == 0) {
        char *t1 = strchr(buf, '\t');
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t1 && t2) {
            *t1 = '\0';
            *t2 = '\0';
            emocon_apply_autostart_state(ctx, buf[0] == '1', (t1[1] == '1') ? 1 : 0, t2 + 1);
        } else if (t1) {
            *t1 = '\0';
            emocon_apply_autostart_state(ctx, buf[0] == '1', -1, t1 + 1);
        } else {
            emocon_apply_autostart_state(ctx, buf[0] == '1', -1, NULL);
        }
    }
    else if (strcmp(kind, "GIF_PROVIDER_STATE") == 0) {
        char *t1 = strchr(buf, '\t');
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        char *t3 = t2 ? strchr(t2 + 1, '\t') : NULL;
        if (t1 && t2 && t3) {
            *t1 = '\0';
            *t2 = '\0';
            *t3 = '\0';
            char *t4 = strchr(t3 + 1, '\t');
            bool pending = false;
            if (t4) {
                *t4 = '\0';
                pending = (t4[1] == '1');
            }
            snprintf(ctx->gif_provider, sizeof(ctx->gif_provider), "%s", buf);
            snprintf(ctx->gif_draft_provider, sizeof(ctx->gif_draft_provider), "%s", buf);
            ctx->klipy_key_saved = (t1[1] == '1');
            ctx->giphy_key_saved = (t2[1] == '1');
            ctx->legacy_gif_key_pending = pending;
            ctx->gif_api_editing = false;
            ctx->view_needs_reload = true;
            /* Cancel any in-flight online search from the previous provider immediately */
            emocon_gif_reset_online_view(ctx);
            emocon_sync_settings_ui(ctx);
            if (strcmp(ctx->page, "gifs") == 0) {
                emocon_request_chips(ctx, "gifs");
            }
            if (ctx->footer_label && t3[1]) {
                gtk_label_set_text(GTK_LABEL(ctx->footer_label), t3 + 1);
            }
        }
    }
    else if (strcmp(kind, "INDEX_HEALTH") == 0) {
        if (buf[0] && buf[1] == '\t' && buf[2]) {
            ctx->gif_index_damaged = (buf[0] == '1');
            ctx->clip_index_damaged = (buf[2] == '1');
            emocon_sync_settings_ui(ctx);
        }
    }
    else if (strcmp(kind, "CONFIG") == 0) {
        emocon_parse_config_kv(ctx, buf);
        emocon_sync_cols_for_width(ctx, ctx->panel_w);
        emocon_apply_theme(ctx);
        emocon_sync_settings_ui(ctx);
        if (strcmp(ctx->page, "emoji") != 0) emocon_request_chips(ctx, ctx->page);
        emocon_request_view(ctx, false);
        const char *msg = (ctx->config_status_msg && ctx->config_status_msg[0])
            ? ctx->config_status_msg
            : (ctx->config_read_only && ctx->config_recovery_msg && ctx->config_recovery_msg[0])
                ? ctx->config_recovery_msg
                : "Backup imported ✓";
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
    }
    g_free(buf);
}

void emocon_host_close(uint64_t handle) {
    AppCtx *ctx = (AppCtx *)(uintptr_t)handle;
    if (!ctx) return;
    if (ctx->clip_pause_tick_id) g_source_remove(ctx->clip_pause_tick_id);
    ctx->clip_pause_tick_id = 0;
    g_clear_weak_pointer(&ctx->clip_pause_btn);
    g_clear_handle_id(&ctx->quit_ibus_id, g_source_remove);
    if (ctx->store_cancel) {
        g_cancellable_cancel(ctx->store_cancel);
        g_clear_object(&ctx->store_cancel);
    }
    emocon_cancel_clip_reads(ctx);
    emocon_cancel_file_dialog(ctx);
    emocon_cancel_snip_request(ctx);
    /* Cancel and collect any delayed DeliverJob timers BEFORE stopping, then combine with any
     * earlier queued IBus text so neither overwrites the other on clipboard escalation! */
    GString *delayed_text = take_pending_deliver_jobs_text(ctx);
    ctx->shutdown_pending_text = g_string_new("");
    ctx->running = false;
    /* Drain/escalate any pending IBus text BEFORE clearing the failure callback! */
    emocon_ibus_restore_sync();
    emocon_ibus_set_fail_cb(NULL, NULL);
    if (delayed_text->len > 0) {
        g_string_append_len(ctx->shutdown_pending_text, delayed_text->str, (gssize)delayed_text->len);
    }
    g_string_free(delayed_text, TRUE);
    if (ctx->shutdown_pending_text->len > 0) {
        if (copy_text_fallback(ctx, ctx->shutdown_pending_text->str)) {
            ctx->shutdown_clip_escalated = true;
        }
    }
    g_string_free(ctx->shutdown_pending_text, TRUE);
    ctx->shutdown_pending_text = NULL;
    /* Give clipboard manager a bounded window to store any shutdown-escalated fallback text. */
    shutdown_flush_clipboard_if_escalated(ctx);
    if (ctx->pending_deliver_jobs) {
        g_ptr_array_free(ctx->pending_deliver_jobs, TRUE);
        ctx->pending_deliver_jobs = NULL;
    }
    if (ctx->clip_fallback_timeout_id) {
        g_source_remove(ctx->clip_fallback_timeout_id);
        ctx->clip_fallback_timeout_id = 0;
    }
    {
        GdkDisplay *disp = gdk_display_get_default();
        GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
        if (cb) g_signal_handlers_disconnect_by_data(cb, ctx);
    }
    if (ctx->search_debounce_id) g_source_remove(ctx->search_debounce_id);
    if (ctx->tick_id) g_source_remove(ctx->tick_id);
    if (ctx->sigusr1_id) g_source_remove(ctx->sigusr1_id);
    if (ctx->sigusr2_id) g_source_remove(ctx->sigusr2_id);
    if (ctx->dbus_owner_id) { g_bus_unown_name(ctx->dbus_owner_id); ctx->dbus_owner_id = 0; }
    if (ctx->dbus_bus && ctx->dbus_reg_id) {
        g_dbus_connection_unregister_object(ctx->dbus_bus, ctx->dbus_reg_id);
        ctx->dbus_reg_id = 0;
    }
    if (ctx->dbus_bus) {
#ifdef __linux__
        GVariant *rel = g_dbus_connection_call_sync(
            ctx->dbus_bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
            "ReleaseName", g_variant_new("(s)", EMOCON_INST_BUS),
            G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 200, NULL, NULL);
        if (rel) g_variant_unref(rel);
#endif
        g_object_unref(ctx->dbus_bus);
        ctx->dbus_bus = NULL;
    }
#ifdef _WIN32
    stop_win32_ipc_listener();
#endif
    /* Note: instance.lock stays held until main.blood finishes final shutdown pruning! */
    if (ctx->edit_debounce_id) g_source_remove(ctx->edit_debounce_id);
    if (ctx->clip_suppress_id) g_source_remove(ctx->clip_suppress_id);
    if (ctx->post_paste_close_id) g_source_remove(ctx->post_paste_close_id);
    if (ctx->activate_map_id) g_source_remove(ctx->activate_map_id);
    if (ctx->reinforce_pos_id) g_source_remove(ctx->reinforce_pos_id);
    if (ctx->remap_focus_id) g_source_remove(ctx->remap_focus_id);
    if (ctx->bg_trim_id) g_source_remove(ctx->bg_trim_id);
    cancel_scroll_restore(ctx);
    if (ctx->gif_sync_idle_id) g_source_remove(ctx->gif_sync_idle_id);
    emocon_gif_cleanup(ctx);
    tighten_config_dir_perms();
    if (ctx->css_monitor) g_object_unref(ctx->css_monitor);
    if (ctx->edit_monitor) g_object_unref(ctx->edit_monitor);
    g_free(ctx->edit_path);
    g_free(ctx->edit_watch_key);
    g_free(ctx->pending_select_val_id);
    g_free(ctx->sheet_val_id);
    g_free(ctx->sheet_chars);
    g_free(ctx->sheet_hover);
    g_free(ctx->sheet_gif_url);
    cancel_view_pump(ctx);
    if (ctx->clip_html_fallbacks) g_hash_table_destroy(ctx->clip_html_fallbacks);
    if (ctx->thumb_tex_cache) g_hash_table_destroy(ctx->thumb_tex_cache);
    if (ctx->section_widgets) g_hash_table_destroy(ctx->section_widgets);
    if (ctx->nav_cells) g_ptr_array_free(ctx->nav_cells, TRUE);
    g_queue_clear_full(&ctx->cmd_queue, g_free);
    if (ctx->win) gtk_window_destroy(GTK_WINDOW(ctx->win));
#ifdef _WIN32
    /* The IPC listener is joined and tracked timers are gone. Discard any
     * queued wake/quit idles that could otherwise run with a stale AppCtx. */
    GSource *ipc_idle;
    while ((ipc_idle = g_main_context_find_source_by_user_data(NULL, ctx)) != NULL)
        g_source_destroy(ipc_idle);
#endif
    g_clear_pointer(&ctx->snips_categories, g_ptr_array_unref);
    g_free(ctx->editor_initial_title);
    g_free(ctx->editor_initial_tags);
    g_free(ctx->editor_initial_cat);
    g_free(ctx->editor_initial_body);
    g_free(ctx->editor_orig_title);
    g_free(ctx->editor_cat);
    g_clear_pointer(&ctx->template_var_names, g_ptr_array_unref);
    g_clear_pointer(&ctx->template_var_entries, g_ptr_array_unref);
    g_free(ctx->quicklook_kind);
    g_free(ctx->quicklook_val_id);
    g_free(ctx->quicklook_body);
    g_free(ctx->css_path);
    g_free(ctx->logo_path);
    g_free(ctx->initial_query);
    g_free(ctx->config_recovery_msg);
    g_free(ctx->config_status_msg);
    g_free(ctx->clip_dir);
    g_free(ctx->gif_dir);
    g_free(ctx->gif_cache_dir);
    g_free(ctx);
}
