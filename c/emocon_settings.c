/* Settings view and preference handlers for Emocon. */
#include "emocon_internal.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *SETTINGS_TAB_KEYS[4] = { "general", "media", "system", "shortcuts" };
static const char *SETTINGS_TAB_LABELS[4] = { "General", "GIFs & Clips", "System", "Shortcuts" };

static const char *placement_desc_for(const char *mode) {
    if (mode && strcmp(mode, "remember") == 0) return "Reopen where you last dragged it";
    if (mode && strcmp(mode, "center") == 0) return "Open centered on active monitor";
    return "Open below pointer on active monitor";
}

static void refresh_hotkey_switch(AppCtx *ctx) {
    if (!ctx || !ctx->sw_hotkey) return;
    ctx->hotkey_checked = true;
    bool prev = ctx->syncing_settings;
    ctx->syncing_settings = true;
    char *out = NULL;
    bool bound = false;
    if (g_spawn_command_line_sync(
            "gsettings get org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/emoji-picker-period/ command",
            &out, NULL, NULL, NULL) && out) {
        bound = (strstr(out, "emocon-toggle") != NULL);
        g_free(out);
    }
    gtk_switch_set_active(GTK_SWITCH(ctx->sw_hotkey), bound);
    ctx->syncing_settings = prev;
}

void emocon_sync_settings_ui(AppCtx *ctx) {
    if (!ctx || !ctx->settings_box) return;
    ctx->syncing_settings = true;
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
        gtk_label_set_text(GTK_LABEL(ctx->place_desc_label), placement_desc_for(ctx->placement_mode));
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
    if (ctx->sw_always_on_top) gtk_switch_set_active(GTK_SWITCH(ctx->sw_always_on_top), ctx->always_on_top);
    if (ctx->sw_bg) gtk_switch_set_active(GTK_SWITCH(ctx->sw_bg), ctx->keep_in_background);
    if (ctx->sw_clipboard) gtk_switch_set_active(GTK_SWITCH(ctx->sw_clipboard), ctx->clipboard_enabled);
    if (ctx->sw_clip_clear_startup) gtk_switch_set_active(GTK_SWITCH(ctx->sw_clip_clear_startup), ctx->clipboard_clear_on_startup);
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
    const char *gprovs[2] = { "klipy", "giphy" };
    for (int i = 0; i < 2; i++) {
        if (ctx->gif_prov_btns[i]) {
            if (strcmp(ctx->gif_provider, gprovs[i]) == 0) gtk_widget_add_css_class(ctx->gif_prov_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->gif_prov_btns[i], "active");
        }
    }
    bool has_gif_key = (ctx->gif_api_key && ctx->gif_api_key[0] != '\0');
    bool show_saved = has_gif_key && !ctx->gif_api_editing;
    if (ctx->gif_api_entry && show_saved) {
        /* Wipe widget whenever switching back to saved state so the key cannot be copied out */
        gtk_editable_set_text(GTK_EDITABLE(ctx->gif_api_entry), "");
    }
    if (ctx->gif_api_input_row) gtk_widget_set_visible(ctx->gif_api_input_row, !show_saved);
    if (ctx->gif_api_saved_row) gtk_widget_set_visible(ctx->gif_api_saved_row, show_saved);
    if (ctx->gif_api_saved_label && show_saved) {
        const char *pname = (strcmp(ctx->gif_provider, "giphy") == 0) ? "GIPHY" : "KLIPY";
        char sbuf[64];
        snprintf(sbuf, sizeof(sbuf), "%s API key saved ✓", pname);
        gtk_label_set_text(GTK_LABEL(ctx->gif_api_saved_label), sbuf);
    }
    if (ctx->gif_api_entry) {
        gtk_entry_set_placeholder_text(GTK_ENTRY(ctx->gif_api_entry),
            has_gif_key ? "Paste new API key" : "Optional API key");
    }
    emocon_redraw_tone_swatches(ctx);
    ctx->syncing_settings = false;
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

static void on_sw_ontop(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->always_on_top = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "always_on_top", ctx->always_on_top ? "1" : "0");
    if (ctx->xid) emocon_x11_set_window_states(ctx->xid, ctx->always_on_top, true);
}

static void install_launcher_and_shortcut(AppCtx *ctx, bool enable) {
    char *cwd = g_get_current_dir();
    const char *home = g_get_home_dir();
    char bin_dir[512], toggle_path[576], icon_dir[512], icon_dst[576], desk_dir[512], desk_path[576];
    snprintf(bin_dir, sizeof(bin_dir), "%s/.local/bin", home);
    snprintf(toggle_path, sizeof(toggle_path), "%s/emocon-toggle", bin_dir);
    snprintf(icon_dir, sizeof(icon_dir), "%s/.local/share/icons/hicolor/scalable/apps", home);
    snprintf(icon_dst, sizeof(icon_dst), "%s/emocon.svg", icon_dir);
    snprintf(desk_dir, sizeof(desk_dir), "%s/.local/share/applications", home);
    snprintf(desk_path, sizeof(desk_path), "%s/emocon.desktop", desk_dir);

    if (enable) {
        g_mkdir_with_parents(bin_dir, 0755);
        g_mkdir_with_parents(icon_dir, 0755);
        g_mkdir_with_parents(desk_dir, 0755);

        char *script = g_strdup_printf(
            "#!/usr/bin/env bash\nset -e\n"
            "if pgrep -x emocon-blood >/dev/null 2>&1; then\n"
            "    pkill -USR1 -x emocon-blood\n    exit 0\nfi\n"
            "cd \"%s\"\nexec ./emocon-blood \"$@\"\n", cwd);
        g_file_set_contents(toggle_path, script, -1, NULL);
        g_chmod(toggle_path, 0755);
        g_free(script);

        char *svg_data = NULL;
        gsize svg_len = 0;
        if (ctx->logo_path && g_file_get_contents(ctx->logo_path, &svg_data, &svg_len, NULL)) {
            g_file_set_contents(icon_dst, svg_data, (gssize)svg_len, NULL);
            g_free(svg_data);
        }

        char *desk = g_strdup_printf(
            "[Desktop Entry]\nType=Application\nName=Emocon\n"
            "Comment=Fast, non-focus-stealing emoji, kaomoji, and symbol picker\n"
            "Exec=%s\nIcon=emocon\nTerminal=false\nCategories=Utility;\nStartupWMClass=Emocon\n",
            toggle_path);
        g_file_set_contents(desk_path, desk, -1, NULL);
        g_free(desk);

        char *cmd = g_strdup_printf(
            "bash -c '"
            "P1=/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/emoji-picker-period/; "
            "P2=/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/emoji-picker-semicolon/; "
            "gsettings set org.gnome.settings-daemon.plugins.media-keys custom-keybindings \"[\x27$P1\x27, \x27$P2\x27]\"; "
            "gsettings set org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P1 name \"Emocon\"; "
            "gsettings set org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P1 binding \"<Super>period\"; "
            "gsettings set org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P1 command \"%s\"; "
            "gsettings set org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P2 name \"Emocon (alternate)\"; "
            "gsettings set org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P2 binding \"<Super>semicolon\"; "
            "gsettings set org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P2 command \"%s\"'",
            toggle_path, toggle_path);
        g_spawn_command_line_sync(cmd, NULL, NULL, NULL, NULL);
        g_free(cmd);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Super+. / Super+; shortcut enabled ✓");
    } else {
        g_spawn_command_line_sync(
            "bash -c '"
            "P1=/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/emoji-picker-period/; "
            "P2=/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/emoji-picker-semicolon/; "
            "gsettings reset org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P1 binding; "
            "gsettings reset org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P1 command; "
            "gsettings reset org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P2 binding; "
            "gsettings reset org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:$P2 command'",
            NULL, NULL, NULL, NULL);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Global shortcut disabled");
    }
    g_free(cwd);
}

static void on_sw_bg(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->keep_in_background = gtk_switch_get_active(GTK_SWITCH(obj));
    emocon_set_setting(ctx, "keep_in_background", ctx->keep_in_background ? "1" : "0");
}

static void on_sw_clipboard(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->clipboard_enabled = gtk_switch_get_active(GTK_SWITCH(obj));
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

static void on_clear_clipboard(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_flush_pending_edit(ctx);
    emocon_clear_thumb_cache(ctx);
    emocon_set_setting(ctx, "clear_clipboard", "1");
    ctx->view_needs_reload = true;
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Clipboard history cleared");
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
    snprintf(ctx->gif_provider, sizeof(ctx->gif_provider), "%s", p);
    emocon_gif_clear_online_cache(ctx);
    emocon_set_setting(ctx, "gif_provider", p);
    ctx->view_needs_reload = true;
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
    const char *raw = gtk_editable_get_text(GTK_EDITABLE(ctx->gif_api_entry));
    char *trimmed = g_strstrip(g_strdup(raw ? raw : ""));
    /* Wipe the widget immediately so the key disappears and cannot be copied out */
    gtk_editable_set_text(GTK_EDITABLE(ctx->gif_api_entry), "");
    gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
    if (ctx->win) gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
    if (!trimmed[0] && ctx->gif_api_editing && ctx->gif_api_key && ctx->gif_api_key[0]) {
        /* User clicked Save with empty replacement box: keep existing key and hide input row */
        g_free(trimmed);
        ctx->gif_api_editing = false;
        emocon_sync_settings_ui(ctx);
        return;
    }
    g_free(ctx->gif_api_key);
    ctx->gif_api_key = trimmed;
    ctx->gif_api_editing = false;
    emocon_gif_clear_online_cache(ctx);
    char *ek = emocon_escape_tsv(ctx->gif_api_key);
    emocon_set_setting(ctx, "gif_api_key", ek);
    g_free(ek);
    ctx->view_needs_reload = true;
    emocon_sync_settings_ui(ctx);
    if (strcmp(ctx->page, "gifs") == 0) {
        emocon_request_chips(ctx, "gifs");
    }
    const char *pname = (strcmp(ctx->gif_provider, "giphy") == 0) ? "GIPHY" : "KLIPY";
    char msg[96];
    if (ctx->gif_api_key[0]) snprintf(msg, sizeof(msg), "%s online GIF search enabled ✓", pname);
    else snprintf(msg, sizeof(msg), "Online GIF search disabled (local vault only)");
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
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
    g_free(ctx->gif_api_key);
    ctx->gif_api_key = g_strdup("");
    ctx->gif_api_editing = false;
    if (ctx->gif_api_entry) gtk_widget_set_can_focus(ctx->gif_api_entry, FALSE);
    emocon_gif_clear_online_cache(ctx);
    emocon_set_setting(ctx, "gif_api_key", "");
    ctx->view_needs_reload = true;
    if (ctx->gif_api_entry) gtk_editable_set_text(GTK_EDITABLE(ctx->gif_api_entry), "");
    emocon_sync_settings_ui(ctx);
    if (strcmp(ctx->page, "gifs") == 0) {
        emocon_request_chips(ctx, "gifs");
    }
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "API key removed (local vault only)");
}

static void on_sw_hotkey(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    bool active = gtk_switch_get_active(GTK_SWITCH(obj));
    install_launcher_and_shortcut(ctx, active);
}

static void on_reinstall_shortcut(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    install_launcher_and_shortcut(ctx, true);
    refresh_hotkey_switch(ctx);
}

static void on_install_bridge(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    g_spawn_command_line_sync(
        "bash -c 'mkdir -p \"$HOME/.local/share/gnome-shell/extensions/emocon-bridge@emocon\" && "
        "cp -r gnome-extension/emocon-bridge@emocon/* \"$HOME/.local/share/gnome-shell/extensions/emocon-bridge@emocon/\" && "
        "(gnome-extensions enable emocon-bridge@emocon || true)'",
        NULL, NULL, NULL, NULL);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "GNOME Shell bridge installed ✓");
}

static void on_export_saved(GObject *source, GAsyncResult *res, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    GFile *f = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, NULL);
    if (f) {
        char *p = g_file_get_path(f);
        if (p) {
            emocon_queue_cmdf(ctx, "EXPORT\t%s", p);
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Backup exported ✓");
            g_free(p);
        }
        g_object_unref(f);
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
    gtk_file_dialog_save(dlg, GTK_WINDOW(ctx->win), NULL, on_export_saved, ctx);
    g_object_unref(dlg);
}

static void on_import_opened(GObject *source, GAsyncResult *res, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    GFile *f = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, NULL);
    if (f) {
        char *p = g_file_get_path(f);
        if (p) {
            emocon_queue_cmdf(ctx, "IMPORT\t%s", p);
            g_free(p);
        }
        g_object_unref(f);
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
    gtk_file_dialog_open(dlg, GTK_WINDOW(ctx->win), NULL, on_import_opened, ctx);
    g_object_unref(dlg);
}

static void on_clear_recents(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_set_setting(ctx, "clear_recents", "1");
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

void emocon_commit_pending_gif_api_draft(AppCtx *ctx) {
    if (!ctx || !ctx->in_settings || !ctx->gif_api_entry || !ctx->gif_api_input_row) return;
    if (!gtk_widget_get_visible(ctx->gif_api_input_row)) return;
    const char *raw = gtk_editable_get_text(GTK_EDITABLE(ctx->gif_api_entry));
    char *trimmed = g_strstrip(g_strdup(raw ? raw : ""));
    gtk_editable_set_text(GTK_EDITABLE(ctx->gif_api_entry), "");
    if (trimmed[0]) {
        g_free(ctx->gif_api_key);
        ctx->gif_api_key = trimmed;
        ctx->gif_api_editing = false;
        emocon_gif_clear_online_cache(ctx);
        char *ek = emocon_escape_tsv(ctx->gif_api_key);
        emocon_set_setting(ctx, "gif_api_key", ek);
        g_free(ek);
        ctx->view_needs_reload = true;
        if (strcmp(ctx->page, "gifs") == 0) {
            emocon_request_chips(ctx, "gifs");
        }
        const char *pname = (strcmp(ctx->gif_provider, "giphy") == 0) ? "GIPHY" : "KLIPY";
        char msg[96];
        snprintf(msg, sizeof(msg), "%s online GIF search enabled ✓", pname);
        if (ctx->footer_label) gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
    } else {
        g_free(trimmed);
    }
}

void emocon_show_settings_tab(AppCtx *ctx, const char *tab) {
    if (!ctx) return;
    ensure_settings_built(ctx);
    const char *target = (tab && tab[0]) ? tab : "general";
    /* Auto-save any pasted GIF API key draft before leaving GIFs & Clips tab */
    if (ctx->in_settings && strcmp(ctx->settings_tab, "media") == 0 && strcmp(target, "media") != 0) {
        emocon_commit_pending_gif_api_draft(ctx);
        ctx->gif_api_editing = false;
    }
    snprintf(ctx->settings_tab, sizeof(ctx->settings_tab), "%s", target);
    ctx->in_settings = true;
    ctx->in_shortcuts = (strcmp(target, "shortcuts") == 0);
    emocon_gif_pause_all(ctx, true);
    emocon_dismiss_action_sheet(ctx);
    gtk_widget_add_css_class(ctx->settings_btn, "active");
    emocon_sync_settings_ui(ctx);
    if (strcmp(target, "system") == 0 && !ctx->hotkey_checked) {
        refresh_hotkey_switch(ctx);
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
    /* Auto-save a newly pasted GIF API key if entered before clicking Back / Esc, then wipe widget */
    emocon_commit_pending_gif_api_draft(ctx);
    ctx->gif_api_editing = false;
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
    ctx->place_desc_label = gtk_label_new(placement_desc_for(ctx->placement_mode));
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

    GtkWidget *gkey_btn = gtk_button_new_with_label("Save");
    gtk_widget_add_css_class(gkey_btn, "emocon-action-pill");
    gtk_widget_set_can_focus(gkey_btn, FALSE);
    g_signal_connect(gkey_btn, "clicked", G_CALLBACK(on_gif_api_save), ctx);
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
    gtk_box_append(GTK_BOX(gcard), go_box);
    gtk_box_append(GTK_BOX(med_root), gcard);

    GtkWidget *ccard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(ccard, "emocon-settings-card");
    ctx->sw_clipboard = add_toggle_row(ccard, "Clipboard history", "Save copied text & images to Snips", G_CALLBACK(on_sw_clipboard), ctx);
    ctx->sw_clip_clear_startup = add_toggle_row(ccard, "Clear clipboard on startup", "Wipe unpinned copies on restart", G_CALLBACK(on_sw_clip_clear_startup), ctx);
    gtk_box_append(GTK_BOX(med_root), ccard);
    gtk_stack_add_named(GTK_STACK(st), med_page, "media");

    /* ---- Tab 3: System (Behavior, Launcher & Data) ---- */
    GtkWidget *sys_root = NULL;
    GtkWidget *sys_page = make_settings_tab_scroll(ctx, &sys_root);

    GtkWidget *sc_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(sc_card, "emocon-settings-card");
    ctx->sw_close_on_pick = add_toggle_row(sc_card, "Close after picking", "Auto-hide panel after inserting", G_CALLBACK(on_sw_close), ctx);
    ctx->sw_always_on_top = add_toggle_row(sc_card, "Keep on top", "Float Emocon above other windows", G_CALLBACK(on_sw_ontop), ctx);
    ctx->sw_hotkey = add_toggle_row(sc_card, "Global toggle shortcut", "Super+. and Super+; toggle Emocon", G_CALLBACK(on_sw_hotkey), ctx);
    ctx->sw_bg = add_toggle_row(sc_card, "Keep running in background", "Stay resident in RAM for instant toggle", G_CALLBACK(on_sw_bg), ctx);

    GtkWidget *srow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_set_homogeneous(GTK_BOX(srow), TRUE);
    GtkWidget *re_btn = gtk_button_new_with_label("Reinstall launcher");
    gtk_widget_add_css_class(re_btn, "emocon-settings-btn");
    gtk_widget_set_can_focus(re_btn, FALSE);
    g_signal_connect(re_btn, "clicked", G_CALLBACK(on_reinstall_shortcut), ctx);
    gtk_box_append(GTK_BOX(srow), re_btn);

    GtkWidget *br_btn = gtk_button_new_with_label("Install GNOME bridge");
    gtk_widget_add_css_class(br_btn, "emocon-settings-btn");
    gtk_widget_set_can_focus(br_btn, FALSE);
    g_signal_connect(br_btn, "clicked", G_CALLBACK(on_install_bridge), ctx);
    gtk_box_append(GTK_BOX(srow), br_btn);
    gtk_box_append(GTK_BOX(sc_card), srow);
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
    gtk_box_append(GTK_BOX(arow), clr);

    GtkWidget *rst = gtk_button_new_with_label("Reset window");
    gtk_widget_add_css_class(rst, "emocon-settings-btn");
    gtk_widget_set_can_focus(rst, FALSE);
    g_signal_connect(rst, "clicked", G_CALLBACK(emocon_on_reset_window), ctx);
    gtk_box_append(GTK_BOX(arow), rst);
    gtk_box_append(GTK_BOX(sys_root), arow);

    GtkWidget *clr_clip = gtk_button_new_with_label("Clear clipboard history");
    gtk_widget_add_css_class(clr_clip, "emocon-settings-btn");
    gtk_widget_add_css_class(clr_clip, "danger");
    gtk_widget_set_can_focus(clr_clip, FALSE);
    g_signal_connect(clr_clip, "clicked", G_CALLBACK(on_clear_clipboard), ctx);
    gtk_box_append(GTK_BOX(sys_root), clr_clip);

    GtkWidget *powered = gtk_label_new("Emocon 2.1 · Powered by Blood 🩸");
    gtk_widget_add_css_class(powered, "emocon-setting-desc");
    gtk_widget_set_halign(powered, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(powered, 4);
    gtk_box_append(GTK_BOX(sys_root), powered);
    gtk_stack_add_named(GTK_STACK(st), sys_page, "system");

    /* ---- Tab 4: Shortcuts (right at the top of Settings!) ---- */
    GtkWidget *key_root = NULL;
    GtkWidget *key_page = make_settings_tab_scroll(ctx, &key_root);

    static const struct { const char *desc; const char *keys; } ROWS[] = {
        { "Toggle Emocon",          "Super + . / ;" },
        { "Move selection",         "Ctrl + Arrows" },
        { "Insert selected",        "Enter" },
        { "Insert (invert close)",  "Shift + Enter" },
        { "Switch main tab",        "Ctrl + 1–5 / Tab" },
        { "Switch sub-menu / tab",  "Ctrl + Shift + ←/→" },
        { "Pin, tones & tags",      "Right-click" },
        { "Clear search / hide",    "Esc" },
        { "Undo / Redo",            "Ctrl + Z / Y" },
        { "Toggle shortcuts",       "Ctrl + /" },
        { "Quit Emocon",            "Ctrl + Q" },
    };

    GtkWidget *kcard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_widget_add_css_class(kcard, "emocon-settings-card");
    gtk_widget_add_css_class(kcard, "emocon-shortcuts-card");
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
