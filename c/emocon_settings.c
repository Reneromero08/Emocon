/* Settings view and preference handlers for Emocon. */
#include "emocon_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void emocon_sync_settings_ui(AppCtx *ctx) {
    ctx->syncing_settings = true;
    const char *themes[3] = { "dark", "light", "system" };
    for (int i = 0; i < 3; i++) {
        if (ctx->theme_btns[i]) {
            if (strcmp(ctx->theme, themes[i]) == 0) gtk_widget_add_css_class(ctx->theme_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->theme_btns[i], "active");
        }
    }
    const char *places[3] = { "cursor", "remember", "center" };
    for (int i = 0; i < 3; i++) {
        if (ctx->place_btns[i]) {
            if (strcmp(ctx->placement_mode, places[i]) == 0) gtk_widget_add_css_class(ctx->place_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->place_btns[i], "active");
        }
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

void emocon_on_settings_toggle(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    ctx->in_settings = !ctx->in_settings;
    emocon_dismiss_action_sheet(ctx);
    if (ctx->in_settings) {
        gtk_widget_add_css_class(ctx->settings_btn, "active");
        emocon_sync_settings_ui(ctx);
    } else {
        gtk_widget_remove_css_class(ctx->settings_btn, "active");
    }
    emocon_update_tab_indicators(ctx);
    gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), ctx->in_settings ? "settings" : "main");
    bool is_emoji = (strcmp(ctx->page, "emoji") == 0);
    gtk_widget_set_visible(ctx->cat_bar, !ctx->in_settings && is_emoji);
    gtk_widget_set_visible(ctx->chip_bar, !ctx->in_settings && !is_emoji);
    gtk_widget_set_visible(ctx->search_entry, !ctx->in_settings);
    if (ctx->in_settings) gtk_widget_set_visible(ctx->tone_bar, FALSE);
    else emocon_request_view(ctx, true);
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

GtkWidget *emocon_build_settings_view(AppCtx *ctx) {
    GtkWidget *sc = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_EXTERNAL, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(sc), FALSE);
    gtk_widget_add_css_class(sc, "emocon-scroll");

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(root, 14);
    gtk_widget_set_margin_end(root, 14);
    gtk_widget_set_margin_top(root, 6);
    gtk_widget_set_margin_bottom(root, 24);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sc), root);

    GtkWidget *hdr = gtk_center_box_new();
    GtkWidget *back = gtk_button_new_with_label("← Back");
    gtk_widget_add_css_class(back, "emocon-action-pill");
    gtk_widget_set_can_focus(back, FALSE);
    g_signal_connect(back, "clicked", G_CALLBACK(emocon_on_settings_toggle), ctx);
    gtk_center_box_set_start_widget(GTK_CENTER_BOX(hdr), back);
    GtkWidget *stitle = gtk_label_new("Settings");
    gtk_widget_add_css_class(stitle, "emocon-settings-title");
    gtk_center_box_set_center_widget(GTK_CENTER_BOX(hdr), stitle);
    gtk_box_append(GTK_BOX(root), hdr);

    /* Appearance */
    GtkWidget *lbl_app = gtk_label_new("Appearance");
    gtk_widget_add_css_class(lbl_app, "emocon-section");
    gtk_label_set_xalign(GTK_LABEL(lbl_app), 0.0f);
    gtk_box_append(GTK_BOX(root), lbl_app);

    GtkWidget *tcard = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(tcard, "emocon-settings-card");
    gtk_box_set_homogeneous(GTK_BOX(tcard), TRUE);
    const char *themes[3] = { "dark", "light", "system" };
    const char *tlabels[3] = { "Dark", "Light", "System" };
    for (int i = 0; i < 3; i++) {
        GtkWidget *b = gtk_button_new_with_label(tlabels[i]);
        gtk_widget_add_css_class(b, "emocon-seg-pill");
        gtk_widget_set_can_focus(b, FALSE);
        g_object_set_data(G_OBJECT(b), "theme", (gpointer)themes[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_theme_btn), ctx);
        ctx->theme_btns[i] = b;
        gtk_box_append(GTK_BOX(tcard), b);
    }
    gtk_box_append(GTK_BOX(root), tcard);

    /* Window placement */
    GtkWidget *lbl_place = gtk_label_new("Window placement");
    gtk_widget_add_css_class(lbl_place, "emocon-section");
    gtk_label_set_xalign(GTK_LABEL(lbl_place), 0.0f);
    gtk_box_append(GTK_BOX(root), lbl_place);

    GtkWidget *pcard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(pcard, "emocon-settings-card");
    const char *pkeys[3] = { "cursor", "remember", "center" };
    const char *ptitles[3] = { "Near cursor", "Last position", "Always center" };
    const char *psubs[3] = {
        "Open below pointer on active monitor",
        "Reopen where you last dragged it",
        "Open centered on last used screen"
    };
    for (int i = 0; i < 3; i++) {
        GtkWidget *b = gtk_button_new();
        gtk_widget_add_css_class(b, "emocon-choice-row");
        gtk_widget_set_can_focus(b, FALSE);
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget *col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
        gtk_widget_set_hexpand(col, TRUE);
        GtkWidget *l1 = gtk_label_new(ptitles[i]);
        gtk_widget_add_css_class(l1, "emocon-setting-name");
        gtk_label_set_xalign(GTK_LABEL(l1), 0.0f);
        GtkWidget *l2 = gtk_label_new(psubs[i]);
        gtk_widget_add_css_class(l2, "emocon-setting-desc");
        gtk_label_set_xalign(GTK_LABEL(l2), 0.0f);
        gtk_box_append(GTK_BOX(col), l1);
        gtk_box_append(GTK_BOX(col), l2);
        gtk_box_append(GTK_BOX(row), col);
        GtkWidget *dot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(dot, "emocon-choice-dot");
        gtk_widget_set_size_request(dot, 10, 10);
        gtk_widget_set_valign(dot, GTK_ALIGN_CENTER);
        gtk_box_append(GTK_BOX(row), dot);
        gtk_button_set_child(GTK_BUTTON(b), row);
        g_object_set_data(G_OBJECT(b), "place", (gpointer)pkeys[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_place_btn), ctx);
        ctx->place_btns[i] = b;
        gtk_box_append(GTK_BOX(pcard), b);
    }
    gtk_box_append(GTK_BOX(root), pcard);

    /* Behavior */
    GtkWidget *lbl_beh = gtk_label_new("Behavior");
    gtk_widget_add_css_class(lbl_beh, "emocon-section");
    gtk_label_set_xalign(GTK_LABEL(lbl_beh), 0.0f);
    gtk_box_append(GTK_BOX(root), lbl_beh);

    GtkWidget *bcard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(bcard, "emocon-settings-card");
    ctx->sw_expand = add_toggle_row(bcard, "Expand recently used", "Show all used items instead of 1 row", G_CALLBACK(on_sw_expand), ctx);

    GtkWidget *lim_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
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
    gtk_box_append(GTK_BOX(bcard), lim_box);

    ctx->sw_close_on_pick = add_toggle_row(bcard, "Close after picking", "Auto-hide panel after inserting a glyph", G_CALLBACK(on_sw_close), ctx);
    ctx->sw_always_on_top = add_toggle_row(bcard, "Keep on top", "Float Emocon above other windows", G_CALLBACK(on_sw_ontop), ctx);
    gtk_box_append(GTK_BOX(root), bcard);

    /* Default skin tone */
    GtkWidget *lbl_tone = gtk_label_new("Default skin tone");
    gtk_widget_add_css_class(lbl_tone, "emocon-section");
    gtk_label_set_xalign(GTK_LABEL(lbl_tone), 0.0f);
    gtk_box_append(GTK_BOX(root), lbl_tone);

    GtkWidget *tone_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(tone_card, "emocon-settings-card");
    gtk_box_append(GTK_BOX(tone_card), emocon_make_tone_strip(ctx, ctx->settings_tone_areas));
    gtk_box_append(GTK_BOX(root), tone_card);

    /* Data & Backup */
    GtkWidget *lbl_data = gtk_label_new("Data");
    gtk_widget_add_css_class(lbl_data, "emocon-section");
    gtk_label_set_xalign(GTK_LABEL(lbl_data), 0.0f);
    gtk_box_append(GTK_BOX(root), lbl_data);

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
    gtk_box_append(GTK_BOX(root), brow);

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
    gtk_box_append(GTK_BOX(root), arow);

    GtkWidget *powered = gtk_label_new("Emocon 2.0 · Powered by Blood");
    gtk_widget_add_css_class(powered, "emocon-setting-desc");
    gtk_widget_set_halign(powered, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(powered, 8);
    gtk_box_append(GTK_BOX(root), powered);

    return sc;
}
