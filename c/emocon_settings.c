/* Settings view and preference handlers for Emocon.
 * Desktop shortcut/launcher & GNOME bridge installation live in Blood (system.blood). */
#include "emocon_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *SETTINGS_TAB_KEYS[4] = { "general", "media", "system", "shortcuts" };
static const char *SETTINGS_TAB_LABELS[4] = { "General", "GIFs & Clips", "System", "Shortcuts" };

static void refresh_hotkey_switch(AppCtx *ctx) {
    if (!ctx || !ctx->sw_hotkey) return;
    ctx->hotkey_checked = true;
    emocon_queue_cmd(ctx, "SYS_CHECK_HOTKEY");
}

static void refresh_autostart_switch(AppCtx *ctx) {
    if (!ctx || !ctx->sw_autostart) return;
    ctx->autostart_checked = true;
    emocon_queue_cmd(ctx, "SYS_CHECK_AUTOSTART");
}

void emocon_apply_autostart_state(AppCtx *ctx, bool enabled, int keep_bg_opt, const char *status_msg) {
    if (!ctx) return;
    bool prev = ctx->syncing_settings;
    ctx->syncing_settings = true;
    ctx->start_on_login = enabled;
    if (ctx->sw_autostart) {
        gtk_switch_set_active(GTK_SWITCH(ctx->sw_autostart), enabled);
    }
    if (keep_bg_opt >= 0) {
        ctx->keep_in_background = (keep_bg_opt != 0);
        if (ctx->sw_bg) {
            gtk_switch_set_active(GTK_SWITCH(ctx->sw_bg), ctx->keep_in_background);
        }
    }
    ctx->syncing_settings = prev;
    if (status_msg && status_msg[0] && ctx->footer_label) {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), status_msg);
    }
}

void emocon_apply_hotkey_state(AppCtx *ctx, bool main_bound, bool snips_bound, const char *status_msg) {
    if (!ctx) return;
    bool prev = ctx->syncing_settings;
    ctx->syncing_settings = true;
    if (ctx->sw_hotkey) {
        gtk_switch_set_active(GTK_SWITCH(ctx->sw_hotkey), main_bound);
    }
    if (ctx->sw_snips_hotkey) {
        gtk_switch_set_active(GTK_SWITCH(ctx->sw_snips_hotkey), snips_bound);
    }
    ctx->syncing_settings = prev;
    if (status_msg && status_msg[0] && ctx->footer_label) {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), status_msg);
    }
}

void emocon_settings_sync_private_copy_hotkey(AppCtx *ctx, bool bound) {
    if (!ctx) return;
    ctx->private_copy_hotkey_enabled = bound;
    if (!ctx->sw_private_copy_hotkey) return;
    bool prev = ctx->syncing_settings;
    ctx->syncing_settings = true;
    gtk_switch_set_active(GTK_SWITCH(ctx->sw_private_copy_hotkey), bound);
    gtk_widget_set_sensitive(ctx->sw_private_copy_hotkey, !ctx->config_read_only);
    ctx->syncing_settings = prev;
}

typedef struct {
    const char *label;
    const char *value;
} SnipsChoice;

static const SnipsChoice CLIP_LIMITS[] = {
    {"25", "25"}, {"50", "50"}, {"100", "100"}, {"250", "250"}, {"∞", "0"}
};
static const SnipsChoice CLIP_BUDGETS[] = {
    {"50M", "52428800"}, {"100M", "104857600"}, {"250M", "262144000"},
    {"500M", "524288000"}, {"1G", "1073741824"}
};
static const SnipsChoice ARCHIVE_DAYS[] = {
    {"1d", "1"}, {"3d", "3"}, {"7d", "7"}, {"14d", "14"}, {"30d", "30"}, {"Off", "0"}
};
static const SnipsChoice DELETE_DAYS[] = {
    {"7d", "7"}, {"14d", "14"}, {"30d", "30"}, {"90d", "90"}, {"Off", "0"}
};
static const SnipsChoice SNIPS_TABS[] = {
    {"Last", "last"}, {"Inbox", "inbox"}, {"All", "all"}, {"Clip", "clipboard"}
};
G_STATIC_ASSERT(G_N_ELEMENTS(SNIPS_TABS) == G_N_ELEMENTS(((AppCtx *)0)->snips_tab_btns));

static void sync_snips_choices(AppCtx *ctx, GtkWidget **buttons, const SnipsChoice *choices,
                               size_t count, uint64_t number, const char *tab) {
    for (size_t i = 0; i < count; i++) {
        if (!buttons[i]) continue;
        bool active = tab ? strcmp(tab, choices[i].value) == 0
                          : number == g_ascii_strtoull(choices[i].value, NULL, 10);
        if (active) gtk_widget_add_css_class(buttons[i], "active");
        else gtk_widget_remove_css_class(buttons[i], "active");
        gtk_widget_set_sensitive(buttons[i], !ctx->config_read_only);
    }
}

void emocon_sync_settings_ui(AppCtx *ctx) {
    emocon_settings_sync_ui(ctx);
}

void emocon_settings_sync_ui(AppCtx *ctx) {
    if (!ctx || !ctx->settings_box) return;
    bool prev = ctx->syncing_settings;
    ctx->syncing_settings = true;
    sync_snips_choices(ctx, ctx->clip_limit_btns, CLIP_LIMITS, G_N_ELEMENTS(CLIP_LIMITS), ctx->clipboard_limit, NULL);
    sync_snips_choices(ctx, ctx->clip_budget_btns, CLIP_BUDGETS, G_N_ELEMENTS(CLIP_BUDGETS), ctx->clipboard_max_bytes, NULL);
    sync_snips_choices(ctx, ctx->clip_arch_days_btns, ARCHIVE_DAYS, G_N_ELEMENTS(ARCHIVE_DAYS), ctx->clipboard_archive_days, NULL);
    sync_snips_choices(ctx, ctx->clip_arch_del_btns, DELETE_DAYS, G_N_ELEMENTS(DELETE_DAYS), ctx->clipboard_archive_delete_days, NULL);
    sync_snips_choices(ctx, ctx->snips_tab_btns, SNIPS_TABS, G_N_ELEMENTS(SNIPS_TABS), 0, ctx->snips_default_tab);
    emocon_settings_sync_private_copy_hotkey(ctx, ctx->private_copy_hotkey_enabled);
    const char *themes[3] = { "dark", "light", "system" };
    for (int i = 0; i < 3; i++) {
        if (ctx->theme_btns[i]) {
            if (strcmp(ctx->theme, themes[i]) == 0) gtk_widget_add_css_class(ctx->theme_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->theme_btns[i], "active");
        }
    }
    const char *dens[3] = { "compact", "normal", "large" };
    for (int i = 0; i < 3; i++) {
        if (ctx->density_btns[i]) {
            if (strcmp(ctx->density, dens[i]) == 0) gtk_widget_add_css_class(ctx->density_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->density_btns[i], "active");
        }
    }
    const char *accs[5] = { "crimson", "blue", "purple", "green", "amber" };
    for (int i = 0; i < 5; i++) {
        if (ctx->accent_btns[i]) {
            if (strcmp(ctx->accent, accs[i]) == 0) gtk_widget_add_css_class(ctx->accent_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->accent_btns[i], "active");
        }
    }
    const char *places[3] = { "cursor", "remember", "center" };
    for (int i = 0; i < 3; i++) {
        if (ctx->place_btns[i]) {
            if (strcmp(ctx->placement_mode, places[i]) == 0) gtk_widget_add_css_class(ctx->place_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->place_btns[i], "active");
        }
    }
    if (ctx->place_desc_label) {
        gtk_label_set_text(GTK_LABEL(ctx->place_desc_label), ctx->placement_desc);
    }
    const int lims[4] = { 12, 24, 36, 48 };
    for (int i = 0; i < 4; i++) {
        if (ctx->limit_btns[i]) {
            if (ctx->recent_limit == lims[i]) gtk_widget_add_css_class(ctx->limit_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->limit_btns[i], "active");
        }
    }
    if (ctx->sw_expand) gtk_switch_set_active(GTK_SWITCH(ctx->sw_expand), ctx->recents_expanded);
    if (ctx->sw_close_on_pick) gtk_switch_set_active(GTK_SWITCH(ctx->sw_close_on_pick), ctx->close_on_pick);
    if (ctx->sw_close_on_enter) gtk_switch_set_active(GTK_SWITCH(ctx->sw_close_on_enter), ctx->close_on_enter);
    if (ctx->sw_always_on_top) gtk_switch_set_active(GTK_SWITCH(ctx->sw_always_on_top), ctx->always_on_top);
    if (ctx->sw_snips_hotkey) gtk_switch_set_active(GTK_SWITCH(ctx->sw_snips_hotkey), ctx->snips_hotkey_enabled);
    if (ctx->sw_bg) gtk_switch_set_active(GTK_SWITCH(ctx->sw_bg), ctx->keep_in_background);
    if (ctx->sw_autostart) gtk_switch_set_active(GTK_SWITCH(ctx->sw_autostart), ctx->start_on_login);
    if (ctx->sw_clipboard) gtk_switch_set_active(GTK_SWITCH(ctx->sw_clipboard), ctx->clipboard_enabled);
    if (ctx->sw_clip_clear_startup) gtk_switch_set_active(GTK_SWITCH(ctx->sw_clip_clear_startup), ctx->clipboard_clear_on_startup);
    if (ctx->sw_clip_auto_gif_url) gtk_switch_set_active(GTK_SWITCH(ctx->sw_clip_auto_gif_url), ctx->clipboard_auto_gif_url);
    if (ctx->sw_strip_markdown_paste) gtk_switch_set_active(GTK_SWITCH(ctx->sw_strip_markdown_paste), ctx->strip_markdown_paste);
    const char *gpmodes[2] = { "file", "url" };
    for (int i = 0; i < 2; i++) {
        if (ctx->gif_paste_btns[i]) {
            if (strcmp(ctx->gif_paste_mode, gpmodes[i]) == 0) gtk_widget_add_css_class(ctx->gif_paste_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->gif_paste_btns[i], "active");
        }
    }
    const char *ganims[2] = { "visible", "hover" };
    for (int i = 0; i < 2; i++) {
        if (ctx->gif_anim_btns[i]) {
            if (strcmp(ctx->gif_animate_mode, ganims[i]) == 0) gtk_widget_add_css_class(ctx->gif_anim_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->gif_anim_btns[i], "active");
        }
    }
    if (ctx->sw_gif_restore_clip) gtk_switch_set_active(GTK_SWITCH(ctx->sw_gif_restore_clip), ctx->gif_restore_clipboard);
    const char *draft_prov = (ctx->gif_draft_provider[0] != '\0') ? ctx->gif_draft_provider : ctx->gif_provider;
    const char *gprovs[2] = { "klipy", "giphy" };
    for (int i = 0; i < 2; i++) {
        if (ctx->gif_prov_btns[i]) {
            if (strcmp(draft_prov, gprovs[i]) == 0) gtk_widget_add_css_class(ctx->gif_prov_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->gif_prov_btns[i], "active");
        }
    }
    bool draft_is_giphy = (strcmp(draft_prov, "giphy") == 0);
    bool draft_has_key = draft_is_giphy ? ctx->giphy_key_saved : ctx->klipy_key_saved;
    bool is_active_prov = (strcmp(draft_prov, ctx->gif_provider) == 0);
    const char *pname = draft_is_giphy ? "GIPHY" : "KLIPY";
    bool show_saved = draft_has_key && !ctx->gif_api_editing;
    if (ctx->gif_api_entry && show_saved) {
        /* Wipe widget whenever switching back to saved state so the key cannot be copied out */
        gtk_editable_set_text(GTK_EDITABLE(ctx->gif_api_entry), "");
    }
    if (ctx->gif_api_sub_label) {
        char dmsg[160];
        if (!draft_has_key || ctx->gif_api_editing) {
            snprintf(dmsg, sizeof(dmsg), "Enable %s search? GIF searches are sent to %s. Saved GIFs stay offline.", pname, pname);
        } else if (!is_active_prov) {
            snprintf(dmsg, sizeof(dmsg), "%s key saved · Click Use %s to switch online search to %s", pname, pname, pname);
        } else {
            snprintf(dmsg, sizeof(dmsg), "%s active · GIF searches are sent to %s. Saved GIFs stay offline.", pname, pname);
        }
        gtk_label_set_text(GTK_LABEL(ctx->gif_api_sub_label), dmsg);
    }
    if (ctx->gif_api_input_row) gtk_widget_set_visible(ctx->gif_api_input_row, !show_saved);
    if (ctx->gif_api_saved_row) gtk_widget_set_visible(ctx->gif_api_saved_row, show_saved);
    if (ctx->gif_api_use_btn) {
        char ubuf[32];
        snprintf(ubuf, sizeof(ubuf), "Use %s", pname);
        gtk_button_set_label(GTK_BUTTON(ctx->gif_api_use_btn), ubuf);
        gtk_widget_set_visible(ctx->gif_api_use_btn, show_saved && !is_active_prov);
    }
    if (ctx->gif_api_saved_label && show_saved) {
        char sbuf[64];
        snprintf(sbuf, sizeof(sbuf), "%s key saved ✓", pname);
        gtk_label_set_text(GTK_LABEL(ctx->gif_api_saved_label), sbuf);
    }
    if (ctx->gif_api_entry) {
        char pbuf[64];
        snprintf(pbuf, sizeof(pbuf), draft_has_key ? "Paste new %s API key" : "Paste %s API key", pname);
        gtk_entry_set_placeholder_text(GTK_ENTRY(ctx->gif_api_entry), pbuf);
    }
    if (ctx->gif_legacy_row) {
        gtk_widget_set_visible(ctx->gif_legacy_row, ctx->legacy_gif_key_pending && !draft_has_key);
    }
    if (ctx->gif_legacy_confirm_btn) {
        char cbuf[48];
        snprintf(cbuf, sizeof(cbuf), "Confirm legacy key for %s", pname);
        gtk_button_set_label(GTK_BUTTON(ctx->gif_legacy_confirm_btn), cbuf);
        gtk_widget_set_sensitive(ctx->gif_legacy_confirm_btn, !ctx->config_read_only);
    }
    if (ctx->rec_gif_btn) gtk_widget_set_visible(ctx->rec_gif_btn, ctx->gif_index_damaged);
    if (ctx->rec_clip_btn) gtk_widget_set_visible(ctx->rec_clip_btn, ctx->clip_index_damaged);
    if (ctx->recovery_row) gtk_widget_set_visible(ctx->recovery_row, ctx->gif_index_damaged || ctx->clip_index_damaged);
    if (ctx->recovery_reset_btn) {
        gtk_widget_set_visible(ctx->recovery_reset_btn, ctx->config_read_only);
    }
    /* Disable config-mutating settings widgets while read-only recovery mode protects config.json */
    gboolean rw = !ctx->config_read_only;
    for (int i = 0; i < 3; i++) {
        if (ctx->theme_btns[i]) gtk_widget_set_sensitive(ctx->theme_btns[i], rw);
        if (ctx->density_btns[i]) gtk_widget_set_sensitive(ctx->density_btns[i], rw);
        if (ctx->place_btns[i]) gtk_widget_set_sensitive(ctx->place_btns[i], rw);
    }
    for (int i = 0; i < 5; i++) {
        if (ctx->accent_btns[i]) gtk_widget_set_sensitive(ctx->accent_btns[i], rw);
    }
    for (int i = 0; i < 4; i++) {
        if (ctx->limit_btns[i]) gtk_widget_set_sensitive(ctx->limit_btns[i], rw);
    }
    for (int i = 0; i < 2; i++) {
        if (ctx->gif_paste_btns[i]) gtk_widget_set_sensitive(ctx->gif_paste_btns[i], rw);
        if (ctx->gif_anim_btns[i]) gtk_widget_set_sensitive(ctx->gif_anim_btns[i], rw);
        if (ctx->gif_prov_btns[i]) gtk_widget_set_sensitive(ctx->gif_prov_btns[i], rw);
    }
    if (ctx->sw_expand) gtk_widget_set_sensitive(ctx->sw_expand, rw);
    if (ctx->sw_close_on_pick) gtk_widget_set_sensitive(ctx->sw_close_on_pick, rw);
    if (ctx->sw_close_on_enter) gtk_widget_set_sensitive(ctx->sw_close_on_enter, rw);
    if (ctx->sw_always_on_top) gtk_widget_set_sensitive(ctx->sw_always_on_top, rw);
    if (ctx->sw_hotkey) gtk_widget_set_sensitive(ctx->sw_hotkey, rw);
    if (ctx->sw_snips_hotkey) gtk_widget_set_sensitive(ctx->sw_snips_hotkey, rw);
    if (ctx->sw_bg) gtk_widget_set_sensitive(ctx->sw_bg, rw);
    if (ctx->sw_autostart) gtk_widget_set_sensitive(ctx->sw_autostart, rw);
    if (ctx->sw_clipboard) gtk_widget_set_sensitive(ctx->sw_clipboard, rw);
    if (ctx->sw_clip_clear_startup) gtk_widget_set_sensitive(ctx->sw_clip_clear_startup, rw);
    if (ctx->sw_clip_auto_gif_url) gtk_widget_set_sensitive(ctx->sw_clip_auto_gif_url, rw);
    if (ctx->sw_strip_markdown_paste) gtk_widget_set_sensitive(ctx->sw_strip_markdown_paste, rw);
    if (ctx->sw_gif_restore_clip) gtk_widget_set_sensitive(ctx->sw_gif_restore_clip, rw);
    if (ctx->gif_api_entry) gtk_widget_set_sensitive(ctx->gif_api_entry, rw);
    if (ctx->gif_api_save_btn) gtk_widget_set_sensitive(ctx->gif_api_save_btn, rw);
    if (ctx->gif_api_use_btn) gtk_widget_set_sensitive(ctx->gif_api_use_btn, rw);
    if (ctx->reinstall_btn) gtk_widget_set_sensitive(ctx->reinstall_btn, rw);
    if (ctx->install_bridge_btn) gtk_widget_set_sensitive(ctx->install_bridge_btn, rw);
    if (ctx->clear_recents_btn) gtk_widget_set_sensitive(ctx->clear_recents_btn, rw);
    if (ctx->reset_window_btn) gtk_widget_set_sensitive(ctx->reset_window_btn, rw);
    emocon_redraw_tone_swatches(ctx);
    ctx->syncing_settings = prev;
}

static void on_theme_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *t = (const char *)g_object_get_data(G_OBJECT(btn), "theme");
    snprintf(ctx->theme, sizeof(ctx->theme), "%s", t);
    emocon_set_setting(ctx, "theme", t);
    emocon_apply_theme(ctx);
    emocon_sync_settings_ui(ctx);
}

static void on_density_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *d = (const char *)g_object_get_data(G_OBJECT(btn), "density");
    snprintf(ctx->density, sizeof(ctx->density), "%s", d);
    emocon_set_setting(ctx, "density", d);
    emocon_sync_cols_for_width(ctx, ctx->panel_w);
    emocon_apply_theme(ctx);
    emocon_sync_settings_ui(ctx);
    emocon_request_view(ctx, true);
}

static void on_accent_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *a = (const char *)g_object_get_data(G_OBJECT(btn), "accent");
    snprintf(ctx->accent, sizeof(ctx->accent), "%s", a);
    emocon_set_setting(ctx, "accent", a);
    emocon_apply_theme(ctx);
    emocon_sync_settings_ui(ctx);
}

static void on_place_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *m = (const char *)g_object_get_data(G_OBJECT(btn), "place");
    snprintf(ctx->placement_mode, sizeof(ctx->placement_mode), "%s", m);
    emocon_set_setting(ctx, "placement_mode", m);
    emocon_sync_settings_ui(ctx);
}

static void on_limit_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *v = (const char *)g_object_get_data(G_OBJECT(btn), "limit");
    ctx->recent_limit = atoi(v);
    emocon_set_setting(ctx, "recent_limit", v);
    emocon_sync_settings_ui(ctx);
    emocon_request_recents(ctx);
}

static void on_sw_expand(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->recents_expanded = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "recents_expanded", ctx->recents_expanded ? "1" : "0");
    emocon_request_recents(ctx);
}

static void on_sw_close(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->close_on_pick = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "close_on_pick", ctx->close_on_pick ? "1" : "0");
}

static void on_sw_close_on_enter(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->close_on_enter = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "close_on_enter", ctx->close_on_enter ? "1" : "0");
}

static void on_sw_ontop(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->always_on_top = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "always_on_top", ctx->always_on_top ? "1" : "0");
    if (ctx->xid) emocon_x11_set_window_states(ctx->xid, ctx->always_on_top, true);
}

#ifdef __linux__
static void request_hotkey_install(AppCtx *ctx, bool enable) {
    char *el = emocon_escape_tsv(ctx->logo_path ? ctx->logo_path : "assets/emocon.svg");
    emocon_queue_cmdf(ctx, "SYS_SET_HOTKEY\t%d\t%s", enable ? 1 : 0, el);
    g_free(el);
}
#endif

#ifndef __APPLE__
static void on_sw_bg(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->keep_in_background = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "keep_in_background", ctx->keep_in_background ? "1" : "0");
}
#endif

#if defined(__linux__) || defined(_WIN32)
static void on_sw_autostart(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    bool active = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_queue_cmdf(ctx, "SYS_SET_AUTOSTART\t%d", active ? 1 : 0);
}
#endif

static void on_sw_clipboard(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings || ctx->config_read_only) return;
    ctx->clipboard_enabled = gtk_switch_get_active(GTK_SWITCH(obj));
    if (!ctx->clipboard_enabled) emocon_cancel_clip_reads(ctx);
    emocon_set_setting(ctx, "clipboard_enabled", ctx->clipboard_enabled ? "1" : "0");
    ctx->view_needs_reload = true;
}

static void on_sw_clip_clear_startup(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->clipboard_clear_on_startup = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "clipboard_clear_on_startup", ctx->clipboard_clear_on_startup ? "1" : "0");
}

static void on_sw_clip_auto_gif_url(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->clipboard_auto_gif_url = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "clipboard_auto_gif_url", ctx->clipboard_auto_gif_url ? "1" : "0");
}

static void on_sw_strip_markdown_paste(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->strip_markdown_paste = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "strip_markdown_paste", ctx->strip_markdown_paste ? "1" : "0");
}

static void on_clear_clipboard(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_flush_pending_edit(ctx);
    emocon_clear_thumb_cache(ctx);
    emocon_set_setting(ctx, "clear_clipboard", "1");
    ctx->view_needs_reload = true;
}

static void on_gif_paste_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *m = (const char *)g_object_get_data(G_OBJECT(btn), "gif_paste");
    snprintf(ctx->gif_paste_mode, sizeof(ctx->gif_paste_mode), "%s", m);
    emocon_set_setting(ctx, "gif_paste_mode", m);
    emocon_sync_settings_ui(ctx);
}

static void on_gif_anim_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *m = (const char *)g_object_get_data(G_OBJECT(btn), "gif_anim");
    snprintf(ctx->gif_animate_mode, sizeof(ctx->gif_animate_mode), "%s", m);
    emocon_set_setting(ctx, "gif_animate_mode", m);
    emocon_sync_settings_ui(ctx);
    emocon_gif_sync_playback(ctx);
}

static void on_sw_gif_restore_clip(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->gif_restore_clipboard = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "gif_restore_clipboard", ctx->gif_restore_clipboard ? "1" : "0");
}

static void on_gif_prov_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *p = (const char *)g_object_get_data(G_OBJECT(btn), "gif_prov");
    if (!p) return;
    /* Switching providers opens an unsaved draft and clears any typed draft key;
     * NEVER copy or transmit the previous provider's credential to the new provider! */
    snprintf(ctx->gif_draft_provider, sizeof(ctx->gif_draft_provider), "%s", p);
    ctx->gif_api_editing = false;
    if (ctx->gif_api_entry) {
        gtk_editable_set_text(GTK_EDITABLE(ctx->gif_api_entry), "");
        gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
    }
    emocon_sync_settings_ui(ctx);
}

static void on_gif_api_entry_click(GtkGestureClick *g, int n_press, double x, double y, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    GtkWidget *w = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(g));
    if (w) gtk_widget_set_can_focus(w, TRUE);
    emocon_on_entry_click_focus(g, n_press, x, y, ctx);
}

static void on_gif_api_save(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->gif_api_entry) return;
    const char *draft_prov = (ctx->gif_draft_provider[0] != '\0') ? ctx->gif_draft_provider : ctx->gif_provider;
    bool draft_has_key = (strcmp(draft_prov, "giphy") == 0) ? ctx->giphy_key_saved : ctx->klipy_key_saved;
    const char *raw = gtk_editable_get_text(GTK_EDITABLE(ctx->gif_api_entry));
    char *trimmed = g_strstrip(g_strdup(raw ? raw : ""));
    /* Wipe the widget immediately so the key disappears and cannot be copied out */
    gtk_editable_set_text(GTK_EDITABLE(ctx->gif_api_entry), "");
    gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
    if (ctx->win) gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
    if (!trimmed[0]) {
        g_free(trimmed);
        if (ctx->gif_api_editing && draft_has_key) {
            ctx->gif_api_editing = false;
            emocon_sync_settings_ui(ctx);
        } else if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Paste an API key to enable online GIF search");
        }
        return;
    }
    /* Commit (provider, key) atomically as one transaction in Blood */
    char *ek = emocon_escape_tsv(trimmed);
    g_free(trimmed);
    emocon_queue_cmdf(ctx, "SET_GIF_PROVIDER_KEY\t%s\t%s", draft_prov, ek);
    g_free(ek);
}

static void on_gif_api_use_saved(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || ctx->config_read_only) return;
    const char *draft_prov = (ctx->gif_draft_provider[0] != '\0') ? ctx->gif_draft_provider : ctx->gif_provider;
    emocon_queue_cmdf(ctx, "SET_GIF_PROVIDER_ONLY\t%s", draft_prov);
}

static void on_gif_legacy_confirm(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || ctx->config_read_only || !ctx->legacy_gif_key_pending) return;
    const char *draft_prov = (ctx->gif_draft_provider[0] != '\0') ? ctx->gif_draft_provider : ctx->gif_provider;
    emocon_queue_cmdf(ctx, "CONFIRM_LEGACY_GIF_KEY\t%s", draft_prov);
}

static void on_gif_api_replace(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return;
    ctx->gif_api_editing = true;
    emocon_sync_settings_ui(ctx);
    if (ctx->gif_api_entry) {
        gtk_widget_set_can_focus(ctx->gif_api_entry, TRUE);
        emocon_activate_window_for_typing(ctx, GDK_CURRENT_TIME);
        gtk_widget_grab_focus(ctx->gif_api_entry);
    }
}

static void on_gif_api_remove(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return;
    const char *draft_prov = (ctx->gif_draft_provider[0] != '\0') ? ctx->gif_draft_provider : ctx->gif_provider;
    ctx->gif_api_editing = false;
    if (ctx->gif_api_entry) {
        gtk_editable_set_text(GTK_EDITABLE(ctx->gif_api_entry), "");
        gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
    }
    emocon_queue_cmdf(ctx, "SET_GIF_PROVIDER_KEY\t%s\t", draft_prov);
}

#ifdef __linux__
static void on_sw_hotkey(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    bool active = gtk_switch_get_active(GTK_SWITCH(obj));
    request_hotkey_install(ctx, active);
}

static void on_sw_snips_hotkey(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    bool active = gtk_switch_get_active(GTK_SWITCH(obj));
    ctx->snips_hotkey_enabled = active;
    emocon_queue_cmdf(ctx, "SYS_SET_SNIPS_HOTKEY\t%d", active ? 1 : 0);
}

static void on_sw_private_copy_hotkey(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = data;
    if (ctx->syncing_settings || ctx->config_read_only) return;
    ctx->private_copy_hotkey_enabled = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_queue_cmdf(ctx, "HOTKEY_SET_PRIVATE_COPY\t%d", ctx->private_copy_hotkey_enabled ? 1 : 0);
}

static void on_reinstall_shortcut(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    char *el = emocon_escape_tsv(ctx->logo_path ? ctx->logo_path : "assets/emocon.svg");
    emocon_queue_cmdf(ctx, "SYS_REINSTALL_LAUNCHER\t%s", el);
    g_free(el);
}

static void on_install_bridge(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_queue_cmd(ctx, "SYS_INSTALL_BRIDGE");
}
#endif

static void on_export_saved(GObject *source, GAsyncResult *res, gpointer data) {
    g_autoptr(GCancellable) cancel = data;
    g_autoptr(GFile) f = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, NULL);
    AppCtx *ctx = emocon_finish_file_dialog(cancel);
    if (ctx && ctx->in_settings && f) {
        char *p = g_file_get_path(f);
        if (p) {
            char *ep = emocon_escape_tsv(p);
            emocon_queue_cmdf(ctx, "EXPORT\t%s", ep);
            g_free(ep);
            g_free(p);
        }
    }
}

static void on_export_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "Export Emocon Backup");
    gtk_file_dialog_set_initial_name(dlg, "emocon-backup.json");
    GFile *home = g_file_new_for_path(g_get_home_dir());
    gtk_file_dialog_set_initial_folder(dlg, home);
    g_object_unref(home);
    GCancellable *cancel = emocon_begin_file_dialog(ctx);
    gtk_file_dialog_save(dlg, GTK_WINDOW(ctx->win), cancel, on_export_saved, g_object_ref(cancel));
    g_object_unref(dlg);
}

static void on_import_opened(GObject *source, GAsyncResult *res, gpointer data) {
    g_autoptr(GCancellable) cancel = data;
    g_autoptr(GFile) f = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, NULL);
    AppCtx *ctx = emocon_finish_file_dialog(cancel);
    if (ctx && ctx->in_settings && f) {
        char *p = g_file_get_path(f);
        if (p) {
            char *ep = emocon_escape_tsv(p);
            emocon_queue_cmdf(ctx, "IMPORT\t%s", ep);
            g_free(ep);
            g_free(p);
        }
    }
}

static void on_import_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "Import Emocon Backup");
    GFile *home = g_file_new_for_path(g_get_home_dir());
    gtk_file_dialog_set_initial_folder(dlg, home);
    g_object_unref(home);
    GCancellable *cancel = emocon_begin_file_dialog(ctx);
    gtk_file_dialog_open(dlg, GTK_WINDOW(ctx->win), cancel, on_import_opened, g_object_ref(cancel));
    g_object_unref(dlg);
}

static void on_clear_recents(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_set_setting(ctx, "clear_recents", "1");
    emocon_request_view(ctx, false);
}

static void on_reset_recovery_config(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_queue_cmd(ctx, "CONFIG_RESET_RECOVERY");
}

static void on_recover_gif_index(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_queue_cmd(ctx, "GIF_RECOVER_INDEX");
    emocon_request_view(ctx, false);
}

static void on_recover_clip_index(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_queue_cmd(ctx, "CLIP_RECOVER_INDEX");
    emocon_request_view(ctx, false);
}

void emocon_on_reset_window(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_set_setting(ctx, "reset_window", "1");
    ctx->panel_w = 360; ctx->panel_h = 400;
    ctx->has_saved_pos = false;
    emocon_sync_cols_for_width(ctx, 360);
    gtk_window_set_default_size(GTK_WINDOW(ctx->win), 360, 400);
    if (ctx->xid) emocon_x11_resize_window(ctx->xid, 360, 400);
    emocon_request_view(ctx, true);
}

static GtkWidget *build_settings_view(AppCtx *ctx);

static void ensure_settings_built(AppCtx *ctx) {
    if (!ctx || ctx->settings_box || !ctx->stack) return;
    ctx->settings_box = build_settings_view(ctx);
    gtk_stack_add_named(GTK_STACK(ctx->stack), ctx->settings_box, "settings");
}

static void update_settings_tab_indicators(AppCtx *ctx) {
    for (int i = 0; i < 4; i++) {
        if (!ctx->settings_tab_btns[i]) continue;
        if (strcmp(ctx->settings_tab, SETTINGS_TAB_KEYS[i]) == 0) {
            gtk_widget_add_css_class(ctx->settings_tab_btns[i], "active");
        } else {
            gtk_widget_remove_css_class(ctx->settings_tab_btns[i], "active");
        }
    }
}

void emocon_discard_pending_gif_api_draft(AppCtx *ctx) {
    if (!ctx) return;
    if (ctx->gif_api_entry) {
        gtk_editable_set_text(GTK_EDITABLE(ctx->gif_api_entry), "");
        gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
    }
    snprintf(ctx->gif_draft_provider, sizeof(ctx->gif_draft_provider), "%s", ctx->gif_provider);
    ctx->gif_api_editing = false;
}

void emocon_show_settings_tab(AppCtx *ctx, const char *tab) {
    if (!ctx) return;
    if (ctx->in_editor) emocon_close_snip_editor(ctx, false);
    if (ctx->in_editor) return;
    ensure_settings_built(ctx);
    const char *target = (tab && tab[0]) ? tab : "general";
    /* Discard any unsaved GIF provider/key draft when leaving GIFs & Clips (explicit Save & enable required!) */
    if (ctx->in_settings && strcmp(ctx->settings_tab, "media") == 0 && strcmp(target, "media") != 0) {
        emocon_discard_pending_gif_api_draft(ctx);
    }
    snprintf(ctx->settings_tab, sizeof(ctx->settings_tab), "%s", target);
    ctx->in_settings = true;
    ctx->in_shortcuts = (strcmp(target, "shortcuts") == 0);
    emocon_gif_pause_all(ctx, true);
    emocon_dismiss_action_sheet(ctx);
    gtk_widget_add_css_class(ctx->settings_btn, "active");
    emocon_sync_settings_ui(ctx);
    if (strcmp(target, "system") == 0) {
        if (!ctx->hotkey_checked) refresh_hotkey_switch(ctx);
        if (!ctx->autostart_checked) refresh_autostart_switch(ctx);
    }
    update_settings_tab_indicators(ctx);
    if (ctx->gif_api_entry) gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
    if (ctx->settings_stack) {
        gtk_stack_set_visible_child_name(GTK_STACK(ctx->settings_stack), target);
    }
    if (ctx->win) gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
    emocon_update_tab_indicators(ctx);
    gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), "settings");
    gtk_widget_set_visible(ctx->cat_bar, FALSE);
    gtk_widget_set_visible(ctx->chip_bar, FALSE);
    gtk_widget_set_visible(ctx->search_entry, FALSE);
    gtk_widget_set_visible(ctx->tone_bar, FALSE);
}

void emocon_step_settings_tab(AppCtx *ctx, int dir) {
    if (!ctx || !ctx->in_settings) return;
    int cur = 0;
    for (int i = 0; i < 4; i++) {
        if (strcmp(ctx->settings_tab, SETTINGS_TAB_KEYS[i]) == 0) { cur = i; break; }
    }
    int next = (cur + dir + 4) % 4;
    emocon_show_settings_tab(ctx, SETTINGS_TAB_KEYS[next]);
}

void emocon_close_overlays(AppCtx *ctx) {
    if (!ctx) return;
    /* Discard any unsaved GIF provider/key draft on Back / Esc (explicit Save & enable required!) */
    emocon_discard_pending_gif_api_draft(ctx);
    if (ctx->gif_api_entry) gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
    ctx->in_settings = false;
    ctx->in_shortcuts = false;
    emocon_dismiss_action_sheet(ctx);
    gtk_widget_remove_css_class(ctx->settings_btn, "active");
    emocon_update_tab_indicators(ctx);
    gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), "main");
    bool is_emoji = (strcmp(ctx->page, "emoji") == 0);
    gtk_widget_set_visible(ctx->cat_bar, is_emoji);
    gtk_widget_set_visible(ctx->chip_bar, !is_emoji);
    gtk_widget_set_visible(ctx->search_entry, TRUE);
    if (is_emoji && strcmp(ctx->active_cat, "People") == 0 && ctx->query[0] == '\0') {
        gtk_widget_set_visible(ctx->tone_bar, TRUE);
    }
    if (!is_emoji) emocon_request_chips(ctx, ctx->page);
    if (ctx->view_needs_reload) {
        ctx->view_needs_reload = false;
        emocon_request_view(ctx, false);
    }
    emocon_gif_sync_playback(ctx);
}

void emocon_show_settings(AppCtx *ctx) {
    if (!ctx) return;
    emocon_show_settings_tab(ctx, "general");
}

void emocon_show_shortcuts(AppCtx *ctx) {
    if (!ctx) return;
    emocon_show_settings_tab(ctx, "shortcuts");
}

void emocon_on_settings_toggle(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->in_settings || ctx->in_shortcuts) emocon_close_overlays(ctx);
    else emocon_show_settings(ctx);
}

static void on_back_to_main_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    emocon_close_overlays((AppCtx *)data);
}

static void on_settings_tab_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *tab = (const char *)g_object_get_data(G_OBJECT(btn), "settings_tab");
    emocon_show_settings_tab(ctx, tab);
}

static GtkWidget *make_back_arrow_btn(AppCtx *ctx, GCallback cb) {
    GtkWidget *back = gtk_button_new();
    gtk_widget_add_css_class(back, "emocon-action-pill");
    gtk_widget_add_css_class(back, "emocon-back-pill");
    gtk_widget_set_size_request(back, 30, 24);
    gtk_widget_set_valign(back, GTK_ALIGN_CENTER);
    gtk_widget_set_can_focus(back, FALSE);
    GtkWidget *back_ico = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(back_ico), 14);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(back_ico), 14);
    gtk_widget_set_halign(back_ico, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(back_ico, GTK_ALIGN_CENTER);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(back_ico), emocon_draw_back_arrow, NULL, NULL);
    gtk_button_set_child(GTK_BUTTON(back), back_ico);
    g_signal_connect(back, "clicked", cb, ctx);
    return back;
}

static GtkWidget *add_toggle_row(GtkWidget *card, const char *title, const char *sub, GCallback cb, AppCtx *ctx) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_valign(row, GTK_ALIGN_CENTER);
    GtkWidget *col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_hexpand(col, TRUE);
    GtkWidget *l1 = gtk_label_new(title);
    gtk_widget_add_css_class(l1, "emocon-setting-name");
    gtk_label_set_xalign(GTK_LABEL(l1), 0.0f);
    GtkWidget *l2 = gtk_label_new(sub);
    gtk_label_set_wrap(GTK_LABEL(l2), TRUE);
    gtk_widget_add_css_class(l2, "emocon-setting-desc");
    gtk_label_set_xalign(GTK_LABEL(l2), 0.0f);
    gtk_box_append(GTK_BOX(col), l1);
    gtk_box_append(GTK_BOX(col), l2);
    gtk_box_append(GTK_BOX(row), col);

    GtkWidget *sw = gtk_switch_new();
    gtk_widget_add_css_class(sw, "emocon-switch");
    gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
    gtk_widget_set_can_focus(sw, FALSE);
    g_signal_connect(sw, "notify::active", cb, ctx);
    gtk_box_append(GTK_BOX(row), sw);
    gtk_box_append(GTK_BOX(card), row);
    return sw;
}

static void on_snips_choice(GtkButton *btn, gpointer data) {
    AppCtx *ctx = data;
    if (ctx->syncing_settings || ctx->config_read_only) return;
    const char *key = g_object_get_data(G_OBJECT(btn), "setting-key");
    const char *value = g_object_get_data(G_OBJECT(btn), "setting-value");
    uint64_t *number = g_object_get_data(G_OBJECT(btn), "setting-number");
    if (number) {
        *number = g_ascii_strtoull(value, NULL, 10);
        ctx->view_needs_reload = true;
    } else {
        g_strlcpy(ctx->snips_default_tab, value, sizeof(ctx->snips_default_tab));
    }
    emocon_set_setting(ctx, key, value);
    emocon_settings_sync_ui(ctx);
}

static void add_snips_choices(AppCtx *ctx, GtkWidget *card, const char *title, const char *key,
                              GtkWidget **buttons, const SnipsChoice *choices, size_t count,
                              uint64_t *number) {
    GtkWidget *group = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *label = gtk_label_new(title);
    gtk_widget_add_css_class(label, "emocon-setting-name");
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_box_append(GTK_BOX(group), label);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(row, "emocon-seg-row");
    gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
    for (size_t i = 0; i < count; i++) {
        GtkWidget *btn = gtk_button_new_with_label(choices[i].label);
        gtk_widget_add_css_class(btn, "emocon-seg-pill");
        gtk_widget_add_css_class(btn, "emocon-seg-btn");
        gtk_widget_set_can_focus(btn, FALSE);
        g_object_set_data(G_OBJECT(btn), "setting-key", (gpointer)key);
        g_object_set_data(G_OBJECT(btn), "setting-value", (gpointer)choices[i].value);
        g_object_set_data(G_OBJECT(btn), "setting-number", number);
        g_signal_connect(btn, "clicked", G_CALLBACK(on_snips_choice), ctx);
        buttons[i] = btn;
        gtk_box_append(GTK_BOX(row), btn);
    }
    gtk_box_append(GTK_BOX(group), row);
    gtk_box_append(GTK_BOX(card), group);
}

static GtkWidget *make_settings_tab_scroll(AppCtx *ctx, GtkWidget **out_root) {
    GtkWidget *sc = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_EXTERNAL, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(sc), FALSE);
    gtk_widget_add_css_class(sc, "emocon-scroll");
    gtk_widget_set_vexpand(sc, TRUE);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(root, 14);
    gtk_widget_set_margin_end(root, 14);
    gtk_widget_set_margin_top(root, 6);
    gtk_widget_set_margin_bottom(root, 16);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sc), root);
    *out_root = root;
    return emocon_wrap_with_thin_scrollbar(ctx, sc);
}

static GtkWidget *build_settings_view(AppCtx *ctx) {
    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_vexpand(outer, TRUE);

    /* Fixed top header: centered Back arrow + Settings title */
    GtkWidget *hdr = gtk_center_box_new();
    gtk_widget_set_margin_start(hdr, 14);
    gtk_widget_set_margin_end(hdr, 14);
    gtk_widget_set_margin_top(hdr, 6);
    gtk_center_box_set_start_widget(GTK_CENTER_BOX(hdr), make_back_arrow_btn(ctx, G_CALLBACK(on_back_to_main_clicked)));
    GtkWidget *stitle = gtk_label_new("Settings");
    gtk_widget_add_css_class(stitle, "emocon-settings-title");
    gtk_center_box_set_center_widget(GTK_CENTER_BOX(hdr), stitle);
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_size_request(spacer, 30, 24);
    gtk_center_box_set_end_widget(GTK_CENTER_BOX(hdr), spacer);
    gtk_box_append(GTK_BOX(outer), hdr);

    /* Compact 4-tab bar pinned at top of Settings (Shortcuts right up front!) */
    GtkWidget *tbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(tbar, "emocon-settings-tabbar");
    for (int i = 0; i < 4; i++) {
        GtkWidget *tb = gtk_button_new_with_label(SETTINGS_TAB_LABELS[i]);
        gtk_widget_add_css_class(tb, "emocon-chipbtn");
        gtk_widget_add_css_class(tb, "emocon-settings-tab");
        gtk_widget_set_hexpand(tb, TRUE);
        gtk_widget_set_can_focus(tb, FALSE);
        g_object_set_data(G_OBJECT(tb), "settings_tab", (gpointer)SETTINGS_TAB_KEYS[i]);
        g_signal_connect(tb, "clicked", G_CALLBACK(on_settings_tab_clicked), ctx);
        ctx->settings_tab_btns[i] = tb;
        gtk_box_append(GTK_BOX(tbar), tb);
    }
    gtk_box_append(GTK_BOX(outer), tbar);

    GtkWidget *st = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(st), GTK_STACK_TRANSITION_TYPE_NONE);
    gtk_stack_set_hhomogeneous(GTK_STACK(st), FALSE);
    gtk_stack_set_vhomogeneous(GTK_STACK(st), FALSE);
    gtk_widget_set_vexpand(st, TRUE);
    ctx->settings_stack = st;

    /* ---- Tab 1: General (Appearance, Skin tone, Placement, Recents) ---- */
    GtkWidget *gen_root = NULL;
    GtkWidget *gen_page = make_settings_tab_scroll(ctx, &gen_root);

    GtkWidget *app_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(app_card, "emocon-settings-card");

    GtkWidget *trow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(trow), TRUE);
    const char *themes[3] = { "dark", "light", "system" };
    const char *tlabels[3] = { "Dark", "Light", "System" };
    for (int i = 0; i < 3; i++) {
        GtkWidget *b = gtk_button_new_with_label(tlabels[i]);
        gtk_widget_add_css_class(b, "emocon-seg-pill");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "theme", (gpointer)themes[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_theme_btn), ctx);
        ctx->theme_btns[i] = b;
        gtk_box_append(GTK_BOX(trow), b);
    }
    gtk_box_append(GTK_BOX(app_card), trow);

    GtkWidget *drow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(drow), TRUE);
    const char *dkeys[3] = { "compact", "normal", "large" };
    const char *dlabels[3] = { "Compact", "Normal", "Large" };
    for (int i = 0; i < 3; i++) {
        GtkWidget *b = gtk_button_new_with_label(dlabels[i]);
        gtk_widget_add_css_class(b, "emocon-seg-pill");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "density", (gpointer)dkeys[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_density_btn), ctx);
        ctx->density_btns[i] = b;
        gtk_box_append(GTK_BOX(drow), b);
    }
    gtk_box_append(GTK_BOX(app_card), drow);

    GtkWidget *arow_acc = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_set_homogeneous(GTK_BOX(arow_acc), TRUE);
    const char *akeys[5] = { "crimson", "blue", "purple", "green", "amber" };
    const char *alabels[5] = { "Crimson", "Blue", "Purple", "Green", "Amber" };
    for (int i = 0; i < 5; i++) {
        GtkWidget *b = gtk_button_new_with_label(alabels[i]);
        gtk_widget_add_css_class(b, "emocon-seg-pill");
        gtk_widget_add_css_class(b, "emocon-accent-pill");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "accent", (gpointer)akeys[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_accent_btn), ctx);
        ctx->accent_btns[i] = b;
        gtk_box_append(GTK_BOX(arow_acc), b);
    }
    gtk_box_append(GTK_BOX(app_card), arow_acc);
    gtk_box_append(GTK_BOX(app_card), emocon_make_tone_strip(ctx, ctx->settings_tone_areas));
    gtk_box_append(GTK_BOX(gen_root), app_card);

    /* Compact Window Placement + Recents card */
    GtkWidget *pr_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(pr_card, "emocon-settings-card");

    GtkWidget *pl_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *pl_l = gtk_label_new("Window placement");
    gtk_widget_add_css_class(pl_l, "emocon-setting-name");
    gtk_label_set_xalign(GTK_LABEL(pl_l), 0.0f);
    gtk_box_append(GTK_BOX(pl_box), pl_l);
    GtkWidget *pl_pills = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(pl_pills), TRUE);
    const char *pkeys[3] = { "cursor", "remember", "center" };
    const char *plabels[3] = { "Near cursor", "Remember", "Center" };
    for (int i = 0; i < 3; i++) {
        GtkWidget *b = gtk_button_new_with_label(plabels[i]);
        gtk_widget_add_css_class(b, "emocon-seg-pill");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "place", (gpointer)pkeys[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_place_btn), ctx);
        ctx->place_btns[i] = b;
        gtk_box_append(GTK_BOX(pl_pills), b);
    }
    gtk_box_append(GTK_BOX(pl_box), pl_pills);
    ctx->place_desc_label = gtk_label_new(ctx->placement_desc);
    gtk_widget_add_css_class(ctx->place_desc_label, "emocon-setting-desc");
    gtk_label_set_xalign(GTK_LABEL(ctx->place_desc_label), 0.0f);
    gtk_box_append(GTK_BOX(pl_box), ctx->place_desc_label);
    gtk_box_append(GTK_BOX(pr_card), pl_box);

    ctx->sw_expand = add_toggle_row(pr_card, "Expand recently used", "Show all used items instead of 1 row", G_CALLBACK(on_sw_expand), ctx);

    GtkWidget *lim_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *lim_l = gtk_label_new("Recently used amount");
    gtk_widget_add_css_class(lim_l, "emocon-setting-name");
    gtk_label_set_xalign(GTK_LABEL(lim_l), 0.0f);
    gtk_box_append(GTK_BOX(lim_box), lim_l);
    GtkWidget *lpills = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(lpills), TRUE);
    const char *lims[4] = { "12", "24", "36", "48" };
    for (int i = 0; i < 4; i++) {
        GtkWidget *b = gtk_button_new_with_label(lims[i]);
        gtk_widget_add_css_class(b, "emocon-seg-pill");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "limit", (gpointer)lims[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_limit_btn), ctx);
        ctx->limit_btns[i] = b;
        gtk_box_append(GTK_BOX(lpills), b);
    }
    gtk_box_append(GTK_BOX(lim_box), lpills);
    gtk_box_append(GTK_BOX(pr_card), lim_box);
    gtk_box_append(GTK_BOX(gen_root), pr_card);
    gtk_stack_add_named(GTK_STACK(st), gen_page, "general");

    /* ---- Tab 2: GIFs & Clips ---- */
    GtkWidget *med_root = NULL;
    GtkWidget *med_page = make_settings_tab_scroll(ctx, &med_root);

    GtkWidget *gcard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(gcard, "emocon-settings-card");

    GtkWidget *gp_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *gp_l = gtk_label_new("GIF click action");
    gtk_widget_add_css_class(gp_l, "emocon-setting-name");
    gtk_label_set_xalign(GTK_LABEL(gp_l), 0.0f);
    gtk_box_append(GTK_BOX(gp_box), gp_l);
    GtkWidget *gp_pills = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(gp_pills), TRUE);
    const char *gpkeys[2] = { "file", "url" };
    const char *gplabels[2] = { "Paste file", "Insert URL" };
    for (int i = 0; i < 2; i++) {
        GtkWidget *b = gtk_button_new_with_label(gplabels[i]);
        gtk_widget_add_css_class(b, "emocon-seg-pill");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "gif_paste", (gpointer)gpkeys[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_gif_paste_btn), ctx);
        ctx->gif_paste_btns[i] = b;
        gtk_box_append(GTK_BOX(gp_pills), b);
    }
    gtk_box_append(GTK_BOX(gp_box), gp_pills);
    gtk_box_append(GTK_BOX(gcard), gp_box);

    GtkWidget *ga_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *ga_l = gtk_label_new("Tile animation");
    gtk_widget_add_css_class(ga_l, "emocon-setting-name");
    gtk_label_set_xalign(GTK_LABEL(ga_l), 0.0f);
    gtk_box_append(GTK_BOX(ga_box), ga_l);
    GtkWidget *ga_pills = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(ga_pills), TRUE);
    const char *gakeys[2] = { "visible", "hover" };
    const char *galabels[2] = { "Visible", "Hover only" };
    for (int i = 0; i < 2; i++) {
        GtkWidget *b = gtk_button_new_with_label(galabels[i]);
        gtk_widget_add_css_class(b, "emocon-seg-pill");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "gif_anim", (gpointer)gakeys[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_gif_anim_btn), ctx);
        ctx->gif_anim_btns[i] = b;
        gtk_box_append(GTK_BOX(ga_pills), b);
    }
    gtk_box_append(GTK_BOX(ga_box), ga_pills);
    gtk_box_append(GTK_BOX(gcard), ga_box);

    ctx->sw_gif_restore_clip = add_toggle_row(
        gcard,
        "Preserve clipboard on GIF paste",
        "Auto-restore previous clipboard after pasting",
        G_CALLBACK(on_sw_gif_restore_clip),
        ctx);

    GtkWidget *go_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *go_l = gtk_label_new("Online search (optional)");
    gtk_widget_add_css_class(go_l, "emocon-setting-name");
    gtk_label_set_xalign(GTK_LABEL(go_l), 0.0f);
    GtkWidget *go_sub = gtk_label_new("Local vault works with zero API keys");
    gtk_widget_add_css_class(go_sub, "emocon-setting-desc");
    gtk_label_set_xalign(GTK_LABEL(go_sub), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(go_sub), TRUE);
    ctx->gif_api_sub_label = go_sub;
    gtk_box_append(GTK_BOX(go_box), go_l);
    gtk_box_append(GTK_BOX(go_box), go_sub);

    GtkWidget *gprov_pills = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(gprov_pills), TRUE);
    const char *gpk[2] = { "klipy", "giphy" };
    const char *gpl[2] = { "KLIPY", "GIPHY" };
    for (int i = 0; i < 2; i++) {
        GtkWidget *b = gtk_button_new_with_label(gpl[i]);
        gtk_widget_add_css_class(b, "emocon-seg-pill");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "gif_prov", (gpointer)gpk[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_gif_prov_btn), ctx);
        ctx->gif_prov_btns[i] = b;
        gtk_box_append(GTK_BOX(gprov_pills), b);
    }
    gtk_box_append(GTK_BOX(go_box), gprov_pills);

    GtkWidget *gkey_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *gkey_e = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(gkey_e), "Optional API key");
    gtk_entry_set_visibility(GTK_ENTRY(gkey_e), FALSE);
    gtk_widget_add_css_class(gkey_e, "emocon-search");
    gtk_widget_add_css_class(gkey_e, "emocon-tags-entry");
    gtk_widget_set_hexpand(gkey_e, TRUE);
    gtk_widget_set_size_request(gkey_e, -1, 30);
    gtk_widget_set_can_focus(gkey_e, FALSE);
    GtkGesture *gkc = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(gkc), GTK_PHASE_CAPTURE);
    g_signal_connect(gkc, "pressed", G_CALLBACK(on_gif_api_entry_click), ctx);
    gtk_widget_add_controller(gkey_e, GTK_EVENT_CONTROLLER(gkc));
    g_signal_connect(gkey_e, "activate", G_CALLBACK(on_gif_api_save), ctx);
    ctx->gif_api_entry = gkey_e;
    gtk_box_append(GTK_BOX(gkey_row), gkey_e);

    GtkWidget *gkey_btn = gtk_button_new_with_label("Save & enable");
    gtk_widget_add_css_class(gkey_btn, "emocon-action-pill");
    gtk_widget_set_can_focus(gkey_btn, FALSE);
    g_signal_connect(gkey_btn, "clicked", G_CALLBACK(on_gif_api_save), ctx);
    ctx->gif_api_save_btn = gkey_btn;
    gtk_box_append(GTK_BOX(gkey_row), gkey_btn);
    ctx->gif_api_input_row = gkey_row;
    gtk_box_append(GTK_BOX(go_box), gkey_row);

    GtkWidget *gsaved_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *gsaved_lbl = gtk_label_new("API key saved ✓");
    gtk_widget_add_css_class(gsaved_lbl, "emocon-setting-desc");
    gtk_label_set_xalign(GTK_LABEL(gsaved_lbl), 0.0f);
    gtk_widget_set_hexpand(gsaved_lbl, TRUE);
    gtk_box_append(GTK_BOX(gsaved_row), gsaved_lbl);
    ctx->gif_api_saved_label = gsaved_lbl;

    GtkWidget *guse_btn = gtk_button_new_with_label("Use");
    gtk_widget_add_css_class(guse_btn, "emocon-action-pill");
    gtk_widget_set_can_focus(guse_btn, FALSE);
    gtk_widget_set_visible(guse_btn, FALSE);
    g_signal_connect(guse_btn, "clicked", G_CALLBACK(on_gif_api_use_saved), ctx);
    ctx->gif_api_use_btn = guse_btn;
    gtk_box_append(GTK_BOX(gsaved_row), guse_btn);

    GtkWidget *grep_btn = gtk_button_new_with_label("Replace");
    gtk_widget_add_css_class(grep_btn, "emocon-action-pill");
    gtk_widget_set_can_focus(grep_btn, FALSE);
    g_signal_connect(grep_btn, "clicked", G_CALLBACK(on_gif_api_replace), ctx);
    gtk_box_append(GTK_BOX(gsaved_row), grep_btn);

    GtkWidget *grem_btn = gtk_button_new_with_label("Remove");
    gtk_widget_add_css_class(grem_btn, "emocon-danger-pill");
    gtk_widget_set_can_focus(grem_btn, FALSE);
    g_signal_connect(grem_btn, "clicked", G_CALLBACK(on_gif_api_remove), ctx);
    gtk_box_append(GTK_BOX(gsaved_row), grem_btn);
    gtk_widget_set_visible(gsaved_row, FALSE);
    ctx->gif_api_saved_row = gsaved_row;
    gtk_box_append(GTK_BOX(go_box), gsaved_row);

    GtkWidget *gleg_row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *gleg_lbl = gtk_label_new("Legacy GIF key paused after upgrade (original provider unverified) — select its provider and confirm:");
    gtk_widget_add_css_class(gleg_lbl, "emocon-setting-desc");
    gtk_label_set_xalign(GTK_LABEL(gleg_lbl), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(gleg_lbl), TRUE);
    gtk_box_append(GTK_BOX(gleg_row), gleg_lbl);
    GtkWidget *gleg_btn = gtk_button_new_with_label("Confirm legacy key");
    gtk_widget_add_css_class(gleg_btn, "emocon-action-pill");
    gtk_widget_set_can_focus(gleg_btn, FALSE);
    g_signal_connect(gleg_btn, "clicked", G_CALLBACK(on_gif_legacy_confirm), ctx);
    ctx->gif_legacy_confirm_btn = gleg_btn;
    gtk_box_append(GTK_BOX(gleg_row), gleg_btn);
    gtk_widget_set_visible(gleg_row, ctx->legacy_gif_key_pending);
    ctx->gif_legacy_row = gleg_row;
    gtk_box_append(GTK_BOX(go_box), gleg_row);
    gtk_box_append(GTK_BOX(gcard), go_box);
    gtk_box_append(GTK_BOX(med_root), gcard);

    GtkWidget *ccard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(ccard, "emocon-settings-card");
    ctx->sw_clipboard = add_toggle_row(ccard, "Clipboard history", "On by default · Stored locally · Skips copies marked sensitive", G_CALLBACK(on_sw_clipboard), ctx);
    ctx->sw_clip_clear_startup = add_toggle_row(ccard, "Clear clipboard on startup", "Wipe unpinned copies on restart", G_CALLBACK(on_sw_clip_clear_startup), ctx);
    ctx->sw_clip_auto_gif_url = add_toggle_row(ccard, "Auto-download copied .gif URLs", "Fetch direct .gif links copied to clipboard", G_CALLBACK(on_sw_clip_auto_gif_url), ctx);
    ctx->sw_strip_markdown_paste = add_toggle_row(ccard, "Strip Markdown on paste", "Clean headings, bold & fences by default · Alt inverts", G_CALLBACK(on_sw_strip_markdown_paste), ctx);
    /* Before the first config snapshot, zero budget and empty tab are invalid.
     * Once loaded, zero count and age values are intentional. */
    if (!ctx->clipboard_max_bytes && !ctx->snips_default_tab[0]) {
        ctx->clipboard_limit = 50;
        ctx->clipboard_max_bytes = 262144000;
        ctx->clipboard_archive_days = 7;
        ctx->clipboard_archive_delete_days = 30;
        g_strlcpy(ctx->snips_default_tab, "last", sizeof(ctx->snips_default_tab));
    }
    add_snips_choices(ctx, ccard, "Active clipboard limit", "clipboard_limit",
                      ctx->clip_limit_btns, CLIP_LIMITS, G_N_ELEMENTS(CLIP_LIMITS), &ctx->clipboard_limit);
    add_snips_choices(ctx, ccard, "Clipboard cache limit", "clipboard_max_bytes",
                      ctx->clip_budget_btns, CLIP_BUDGETS, G_N_ELEMENTS(CLIP_BUDGETS), &ctx->clipboard_max_bytes);
    add_snips_choices(ctx, ccard, "Auto-archive after", "clipboard_archive_days",
                      ctx->clip_arch_days_btns, ARCHIVE_DAYS, G_N_ELEMENTS(ARCHIVE_DAYS), &ctx->clipboard_archive_days);
    add_snips_choices(ctx, ccard, "Delete archive after", "clipboard_archive_delete_days",
                      ctx->clip_arch_del_btns, DELETE_DAYS, G_N_ELEMENTS(DELETE_DAYS), &ctx->clipboard_archive_delete_days);
    add_snips_choices(ctx, ccard, "Snips default tab", "snips_default_tab",
                      ctx->snips_tab_btns, SNIPS_TABS, G_N_ELEMENTS(SNIPS_TABS), NULL);
    gtk_box_append(GTK_BOX(med_root), ccard);
    gtk_stack_add_named(GTK_STACK(st), med_page, "media");

    /* ---- Tab 3: System (Behavior, Launcher & Data) ---- */
    GtkWidget *sys_root = NULL;
    GtkWidget *sys_page = make_settings_tab_scroll(ctx, &sys_root);

    GtkWidget *sc_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(sc_card, "emocon-settings-card");
    ctx->sw_close_on_pick = add_toggle_row(sc_card, "Close after picking", "Auto-hide panel after clicking or pressing Enter", G_CALLBACK(on_sw_close), ctx);
    ctx->sw_close_on_enter = add_toggle_row(sc_card, "Close on Enter", "Auto-hide panel when inserting with Enter", G_CALLBACK(on_sw_close_on_enter), ctx);
    ctx->sw_always_on_top = add_toggle_row(sc_card, "Keep on top", "Float Emocon above other windows", G_CALLBACK(on_sw_ontop), ctx);
#ifdef __linux__
    if (ctx->gnome_session) {
        ctx->sw_hotkey = add_toggle_row(sc_card, "Global toggle shortcut", "Super+. and Super+; toggle Emocon", G_CALLBACK(on_sw_hotkey), ctx);
        ctx->sw_snips_hotkey = add_toggle_row(sc_card, "Snips shortcut (Super+V)", "Open Snips & Clipboard directly with Super+V", G_CALLBACK(on_sw_snips_hotkey), ctx);
        ctx->sw_private_copy_hotkey = add_toggle_row(sc_card, "Private copy (Super+Shift+C)", "Copy without saving to Snips clipboard history", G_CALLBACK(on_sw_private_copy_hotkey), ctx);
    }
#endif
#ifndef __APPLE__
    ctx->sw_bg = add_toggle_row(sc_card, "Keep running in background", "Stay resident in RAM for instant toggle", G_CALLBACK(on_sw_bg), ctx);
#endif
#if defined(__linux__) || defined(_WIN32)
    ctx->sw_autostart = add_toggle_row(sc_card, "Start in background on login", "Launch silently on sign-in for instant toggle", G_CALLBACK(on_sw_autostart), ctx);
#endif

#ifdef __linux__
    GtkWidget *srow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_set_homogeneous(GTK_BOX(srow), TRUE);
    GtkWidget *re_btn = gtk_button_new_with_label("Reinstall launcher");
    gtk_widget_add_css_class(re_btn, "emocon-settings-btn");
    gtk_widget_set_can_focus(re_btn, FALSE);
    g_signal_connect(re_btn, "clicked", G_CALLBACK(on_reinstall_shortcut), ctx);
    ctx->reinstall_btn = re_btn;
    gtk_box_append(GTK_BOX(srow), re_btn);

    if (ctx->gnome_session) {
        GtkWidget *br_btn = gtk_button_new_with_label("Install GNOME bridge");
        gtk_widget_add_css_class(br_btn, "emocon-settings-btn");
        gtk_widget_set_can_focus(br_btn, FALSE);
        g_signal_connect(br_btn, "clicked", G_CALLBACK(on_install_bridge), ctx);
        ctx->install_bridge_btn = br_btn;
        gtk_box_append(GTK_BOX(srow), br_btn);
    }
    gtk_box_append(GTK_BOX(sc_card), srow);
#endif
    gtk_box_append(GTK_BOX(sys_root), sc_card);

    GtkWidget *brow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_set_homogeneous(GTK_BOX(brow), TRUE);
    GtkWidget *exp_btn = gtk_button_new_with_label("Export backup");
    gtk_widget_add_css_class(exp_btn, "emocon-settings-btn");
    gtk_widget_set_can_focus(exp_btn, FALSE);
    g_signal_connect(exp_btn, "clicked", G_CALLBACK(on_export_clicked), ctx);
    gtk_box_append(GTK_BOX(brow), exp_btn);

    GtkWidget *imp_btn = gtk_button_new_with_label("Import backup");
    gtk_widget_add_css_class(imp_btn, "emocon-settings-btn");
    gtk_widget_set_can_focus(imp_btn, FALSE);
    g_signal_connect(imp_btn, "clicked", G_CALLBACK(on_import_clicked), ctx);
    gtk_box_append(GTK_BOX(brow), imp_btn);
    gtk_box_append(GTK_BOX(sys_root), brow);

    GtkWidget *arow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_set_homogeneous(GTK_BOX(arow), TRUE);
    GtkWidget *clr = gtk_button_new_with_label("Clear recents");
    gtk_widget_add_css_class(clr, "emocon-settings-btn");
    gtk_widget_add_css_class(clr, "danger");
    gtk_widget_set_can_focus(clr, FALSE);
    g_signal_connect(clr, "clicked", G_CALLBACK(on_clear_recents), ctx);
    ctx->clear_recents_btn = clr;
    gtk_box_append(GTK_BOX(arow), clr);

    GtkWidget *rst = gtk_button_new_with_label("Reset window");
    gtk_widget_add_css_class(rst, "emocon-settings-btn");
    gtk_widget_set_can_focus(rst, FALSE);
    g_signal_connect(rst, "clicked", G_CALLBACK(emocon_on_reset_window), ctx);
    ctx->reset_window_btn = rst;
    gtk_box_append(GTK_BOX(arow), rst);
    gtk_box_append(GTK_BOX(sys_root), arow);

    GtkWidget *clr_clip = gtk_button_new_with_label("Clear unpinned history");
    gtk_widget_add_css_class(clr_clip, "emocon-settings-btn");
    gtk_widget_add_css_class(clr_clip, "danger");
    gtk_widget_set_can_focus(clr_clip, FALSE);
    g_signal_connect(clr_clip, "clicked", G_CALLBACK(on_clear_clipboard), ctx);
    gtk_box_append(GTK_BOX(sys_root), clr_clip);

    GtkWidget *rrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_set_homogeneous(GTK_BOX(rrow), TRUE);
    GtkWidget *rec_gif = gtk_button_new_with_label("Rebuild GIF index");
    gtk_widget_add_css_class(rec_gif, "emocon-settings-btn");
    gtk_widget_set_can_focus(rec_gif, FALSE);
    gtk_widget_set_visible(rec_gif, ctx->gif_index_damaged);
    g_signal_connect(rec_gif, "clicked", G_CALLBACK(on_recover_gif_index), ctx);
    ctx->rec_gif_btn = rec_gif;
    gtk_box_append(GTK_BOX(rrow), rec_gif);

    GtkWidget *rec_clip = gtk_button_new_with_label("Rebuild Clipboard index");
    gtk_widget_add_css_class(rec_clip, "emocon-settings-btn");
    gtk_widget_set_can_focus(rec_clip, FALSE);
    gtk_widget_set_visible(rec_clip, ctx->clip_index_damaged);
    g_signal_connect(rec_clip, "clicked", G_CALLBACK(on_recover_clip_index), ctx);
    ctx->rec_clip_btn = rec_clip;
    gtk_box_append(GTK_BOX(rrow), rec_clip);
    gtk_widget_set_visible(rrow, ctx->gif_index_damaged || ctx->clip_index_damaged);
    ctx->recovery_row = rrow;
    gtk_box_append(GTK_BOX(sys_root), rrow);

    ctx->recovery_reset_btn = gtk_button_new_with_label("Reset damaged settings (keeps backup)");
    gtk_widget_add_css_class(ctx->recovery_reset_btn, "emocon-settings-btn");
    gtk_widget_add_css_class(ctx->recovery_reset_btn, "danger");
    gtk_widget_set_can_focus(ctx->recovery_reset_btn, FALSE);
    gtk_widget_set_visible(ctx->recovery_reset_btn, ctx->config_read_only);
    g_signal_connect(ctx->recovery_reset_btn, "clicked", G_CALLBACK(on_reset_recovery_config), ctx);
    gtk_box_append(GTK_BOX(sys_root), ctx->recovery_reset_btn);

    GtkWidget *powered = gtk_label_new("Emocon 2.2.0 · Powered by Blood 🩸");
    gtk_widget_add_css_class(powered, "emocon-setting-desc");
    gtk_widget_set_halign(powered, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(powered, 4);
    gtk_box_append(GTK_BOX(sys_root), powered);
    gtk_stack_add_named(GTK_STACK(st), sys_page, "system");

    /* ---- Tab 4: Shortcuts (right at the top of Settings!) ---- */
    GtkWidget *key_root = NULL;
    GtkWidget *key_page = make_settings_tab_scroll(ctx, &key_root);

    static const struct { const char *desc; const char *keys; } ROWS[] = {
#ifdef _WIN32
        { "Toggle Emocon",          "Win + Shift + ." },
#elif defined(__APPLE__)
        { "Paste fallback",         "Cmd + V" },
#else
        { "Toggle Emocon",          "Super + . / ;" },
        { "Open Snips & Clipboard", "Super + V" },
        { "Private copy (no save)", "Super + Shift + C" },
#endif
        { "Move selection",         "Ctrl + Arrows" },
        { "Insert & close",         "Enter" },
        { "Insert (stay / invert)", "Shift + Enter" },
        { "Paste clean (strip Markdown)", "Alt + Enter" },
        { "Quick Look preview (Snips)", "Space" },
        { "Save note / snip in Editor", "Ctrl + S" },
        { "Switch main tab",        "Ctrl + 1–5 / Tab" },
        { "Switch sub-menu / tab",  "Ctrl + Shift + ←/→" },
        { "Reorder snip",           "Ctrl + Shift + ↑/↓" },
        { "Pin, tones & tags",      "Right-click" },
        { "Clear search / hide",    "Esc" },
        { "Undo / Redo",            "Ctrl + Z / Y" },
        { "Toggle shortcuts",       "Ctrl + /" },
        { "Quit Emocon",            "Ctrl + Q" },
    };

    GtkWidget *kcard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_widget_add_css_class(kcard, "emocon-settings-card");
    gtk_widget_add_css_class(kcard, "emocon-shortcuts-card");
#ifdef _WIN32
    {
        int hst = emocon_bridge_hotkey_status();
        const char *hmsg = (hst == 2)
            ? "Win+Shift+. could not register (used by another app)"
            : (hst == 1 ? "Win+Shift+. active while Emocon is running" : "Win+Shift+. toggles Emocon while running");
        GtkWidget *hlbl = gtk_label_new(hmsg);
        gtk_widget_add_css_class(hlbl, "emocon-setting-desc");
        gtk_label_set_xalign(GTK_LABEL(hlbl), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(hlbl), TRUE);
        gtk_box_append(GTK_BOX(kcard), hlbl);
    }
#elif defined(__APPLE__)
    {
        GtkWidget *mlbl = gtk_label_new("macOS support is experimental · Emocon copies items for Cmd+V paste.");
        gtk_widget_add_css_class(mlbl, "emocon-setting-desc");
        gtk_label_set_xalign(GTK_LABEL(mlbl), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(mlbl), TRUE);
        gtk_box_append(GTK_BOX(kcard), mlbl);
    }
#endif
    for (size_t i = 0; i < sizeof(ROWS) / sizeof(ROWS[0]); i++) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget *dlbl = gtk_label_new(ROWS[i].desc);
        gtk_widget_add_css_class(dlbl, "emocon-shortcut-desc");
        gtk_label_set_xalign(GTK_LABEL(dlbl), 0.0f);
        gtk_widget_set_hexpand(dlbl, TRUE);
        gtk_label_set_ellipsize(GTK_LABEL(dlbl), PANGO_ELLIPSIZE_END);
        gtk_box_append(GTK_BOX(row), dlbl);

        GtkWidget *klbl = gtk_label_new(ROWS[i].keys);
        gtk_widget_add_css_class(klbl, "emocon-kbd");
        gtk_widget_set_valign(klbl, GTK_ALIGN_CENTER);
        gtk_box_append(GTK_BOX(row), klbl);
        gtk_box_append(GTK_BOX(kcard), row);
    }
    gtk_box_append(GTK_BOX(key_root), kcard);
    gtk_stack_add_named(GTK_STACK(st), key_page, "shortcuts");

    gtk_box_append(GTK_BOX(outer), st);
    return outer;
}
