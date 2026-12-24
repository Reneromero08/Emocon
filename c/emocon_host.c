/* Lean GTK4 + libadwaita host driven by Blood's in-memory event loop.
 * All catalog, search, config, skin-tone, and layout logic run in Blood against
 * cached RAM state; this file owns only GTK widgets, X11/IBus delivery, and window lifecycle. */
#include "emocon_internal.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

void emocon_request_view(AppCtx *ctx, bool preserve_scroll) {
    emocon_queue_cmdf(ctx, "VIEW\t%s\t%s\t%s\t%d", ctx->page, ctx->active_cat, ctx->query, preserve_scroll ? 1 : 0);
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
    snprintf(ctx->placement_mode, sizeof(ctx->placement_mode), "cursor");
    ctx->recents_expanded = true;
    ctx->close_on_pick = false;
    ctx->always_on_top = true;
    ctx->recent_limit = 24;
    ctx->tone_index = 0;
    ctx->panel_w = 360;
    ctx->panel_h = 400;
    ctx->has_saved_pos = false;
    bool got_x = false, got_y = false;

    if (!kv_in) return;
    char *dup = g_strdup(kv_in);
    char *saveptr = NULL;
    for (char *line = strtok_r(dup, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *k = line, *v = eq + 1;
        if (strcmp(k, "theme") == 0) snprintf(ctx->theme, sizeof(ctx->theme), "%s", v);
        else if (strcmp(k, "placement_mode") == 0) snprintf(ctx->placement_mode, sizeof(ctx->placement_mode), "%s", v);
        else if (strcmp(k, "recents_expanded") == 0) ctx->recents_expanded = (strcmp(v, "1") == 0);
        else if (strcmp(k, "close_on_pick") == 0) ctx->close_on_pick = (strcmp(v, "1") == 0);
        else if (strcmp(k, "always_on_top") == 0) ctx->always_on_top = (strcmp(v, "1") == 0);
        else if (strcmp(k, "recent_limit") == 0) ctx->recent_limit = atoi(v);
        else if (strcmp(k, "tone_index") == 0) ctx->tone_index = atoi(v);
        else if (strcmp(k, "window_w") == 0) ctx->panel_w = atoi(v);
        else if (strcmp(k, "window_h") == 0) ctx->panel_h = atoi(v);
        else if (strcmp(k, "window_x") == 0) { ctx->saved_x = atoi(v); got_x = true; }
        else if (strcmp(k, "window_y") == 0) { ctx->saved_y = atoi(v); got_y = true; }
    }
    g_free(dup);
    ctx->has_saved_pos = (got_x && got_y);
    ctx->last_saved_w = ctx->panel_w;
    ctx->last_saved_h = ctx->panel_h;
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
}

void emocon_sync_cols_for_width(AppCtx *ctx, int w) {
    uint64_t packed = emocon_blood_grid_cols((uint64_t)(w > 0 ? w : 360));
    ctx->emoji_cols = (int)((packed >> 16) & 0xFF);
    ctx->kao_cols = (int)((packed >> 8) & 0xFF);
    ctx->sym_cols = (int)(packed & 0xFF);
}

static unsigned long get_window_xid(AppCtx *ctx) {
    GdkSurface *surf = gtk_native_get_surface(GTK_NATIVE(ctx->win));
    if (surf && GDK_IS_X11_SURFACE(surf)) {
        return (unsigned long)gdk_x11_surface_get_xid(surf);
    }
    return ctx->xid;
}

void emocon_activate_window_for_typing(AppCtx *ctx, guint32 ev_time) {
    ctx->search_active = true;
    unsigned long xid = get_window_xid(ctx);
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
} DeliverJob;

static gboolean remap_after_search_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->xid) {
        emocon_x11_map_no_focus(
            ctx->xid, ctx->always_on_top, true,
            ctx->has_pre_unmap_pos, ctx->pre_unmap_x, ctx->pre_unmap_y,
            ctx->panel_w, ctx->panel_h);
    }
    ctx->restoring_focus = false;
    return G_SOURCE_REMOVE;
}

static gboolean commit_after_unmap_cb(gpointer data) {
    DeliverJob *job = (DeliverJob *)data;
    emocon_ibus_commit(job->text);
    AppCtx *ctx = job->ctx;
    g_free(job->text);
    g_free(job);
    if (ctx->close_on_pick) {
        ctx->restoring_focus = false;
        emocon_quit(ctx);
        return G_SOURCE_REMOVE;
    }
    g_timeout_add(85, remap_after_search_cb, ctx);
    return G_SOURCE_REMOVE;
}

void emocon_deliver_text(AppCtx *ctx, const char *chars) {
    if (!chars || !*chars || getenv("EMOCON_SELFTEST")) return;
    if (ctx->search_active || gtk_window_is_active(GTK_WINDOW(ctx->win))) {
        ctx->search_active = false;
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
        if (emocon_bridge_focus_last()) {
            emocon_ibus_commit(chars);
            if (ctx->close_on_pick) emocon_quit(ctx);
            return;
        }
        if (ctx->xid && !ctx->restoring_focus) {
            ctx->restoring_focus = true;
            ctx->has_pre_unmap_pos = emocon_x11_get_window_pos(ctx->xid, &ctx->pre_unmap_x, &ctx->pre_unmap_y);
            gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
            emocon_x11_withdraw_window(ctx->xid);
            DeliverJob *job = g_new0(DeliverJob, 1);
            job->ctx = ctx;
            job->text = g_strdup(chars);
            g_timeout_add(75, commit_after_unmap_cb, job);
            return;
        }
    }
    emocon_ibus_commit(chars);
    if (ctx->close_on_pick) emocon_quit(ctx);
}

/* ---- Grid cells & section builder ---- */

typedef struct {
    AppCtx *ctx;
    char *kind;
    char *val_id;
    char *chars;
    char *hover;
} CellData;

static void cell_data_free(gpointer p, GClosure *c) {
    (void)c;
    CellData *d = (CellData *)p;
    g_free(d->kind); g_free(d->val_id); g_free(d->chars); g_free(d->hover);
    g_free(d);
}

static gboolean clear_cell_flash_cb(gpointer data) {
    GtkWidget *w = GTK_WIDGET(data);
    gtk_widget_remove_css_class(w, "emocon-cell-flash");
    g_object_unref(w);
    return G_SOURCE_REMOVE;
}

static void on_cell_clicked(GtkButton *btn, gpointer user_data) {
    CellData *d = (CellData *)user_data;
    if (btn) {
        gtk_widget_add_css_class(GTK_WIDGET(btn), "emocon-cell-flash");
        g_timeout_add(130, clear_cell_flash_cb, g_object_ref(btn));
    }
    emocon_queue_cmdf(d->ctx, "RECENT\t%s\t%s", d->kind, d->val_id);
    emocon_deliver_text(d->ctx, d->chars);
    if (strcmp(d->ctx->page, "emoji") == 0 && d->ctx->query[0] == '\0'
        && strcmp(d->ctx->active_cat, EMOJI_CATS[0]) == 0) {
        emocon_request_recents(d->ctx);
    }
}

static void on_cell_right_click(GtkGestureClick *g, int n_press, double x, double y, gpointer user_data) {
    (void)g; (void)n_press; (void)x; (void)y;
    CellData *d = (CellData *)user_data;
    emocon_request_item_sheet(d->ctx, d->kind, d->val_id, d->chars, d->hover);
}

static void on_cell_enter(GtkEventControllerMotion *m, double x, double y, gpointer user_data) {
    (void)m; (void)x; (void)y;
    CellData *d = (CellData *)user_data;
    char msg[192];
    snprintf(msg, sizeof(msg), "%s  %s", d->chars, d->hover);
    gtk_label_set_text(GTK_LABEL(d->ctx->footer_label), msg);
    gtk_widget_add_css_class(d->ctx->footer_label, "active");
}

static void on_cell_leave(GtkEventControllerMotion *m, gpointer user_data) {
    (void)m;
    CellData *d = (CellData *)user_data;
    gtk_label_set_text(GTK_LABEL(d->ctx->footer_label), "Right-click for tones, tags & pin");
    gtk_widget_remove_css_class(d->ctx->footer_label, "active");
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

static void populate_sections_from_buf(AppCtx *ctx, char *buf, GtkWidget *recents_target, GtkWidget *main_target) {
    GtkWidget *cur_grid = NULL;
    char cur_sec_kind[32] = "";
    int col = 0, row = 0, max_col = 0;
    int cols = ctx->emoji_cols;

    char *saveptr = NULL;
    for (char *line = strtok_r(buf, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
        if (line[0] == 'T' && line[1] == '\t') {
            gtk_widget_set_visible(ctx->tone_bar, line[2] == '1');
        } else if (line[0] == 'S' && line[1] == '\t') {
            if (cur_grid && max_col > 0 && max_col < cols) {
                for (int c = max_col; c < cols; c++) {
                    GtkWidget *sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
                    gtk_widget_set_hexpand(sp, TRUE);
                    gtk_grid_attach(GTK_GRID(cur_grid), sp, c, 0, 1, 1);
                }
            }
            char *p1 = line + 2;
            char *t2 = strchr(p1, '\t');
            if (!t2) continue;
            *t2 = '\0';
            const char *title = p1;
            char *p2 = t2 + 1;
            int total_count = 0;
            char *t3 = strchr(p2, '\t');
            if (t3) { *t3 = '\0'; total_count = atoi(t3 + 1); }
            const char *skind = p2;
            snprintf(cur_sec_kind, sizeof(cur_sec_kind), "%s", skind);

            bool is_rec_sec = (strcmp(skind, "recents") == 0 || strcmp(skind, "pinned") == 0);
            GtkWidget *dest = (is_rec_sec && recents_target) ? recents_target : main_target;
            if (!dest) { cur_grid = NULL; continue; }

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
            }
            gtk_box_append(GTK_BOX(dest), hdr);
            if (main_target && ctx->section_widgets) {
                g_hash_table_insert(ctx->section_widgets, g_strdup(title), hdr);
            }

            cur_grid = gtk_grid_new();
            gtk_grid_set_column_homogeneous(GTK_GRID(cur_grid), TRUE);
            gtk_grid_set_row_homogeneous(GTK_GRID(cur_grid), TRUE);
            gtk_widget_set_margin_start(cur_grid, 14);
            gtk_widget_set_margin_end(cur_grid, 14);
            gtk_widget_set_margin_top(cur_grid, 2);
            if (strcmp(skind, "kaomoji") == 0) {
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
        } else if (line[0] == 'I' && line[1] == '\t' && cur_grid) {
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
            const char *kind = f[0], *val_id = f[1], *chars = f[2], *hover = f[3];
            int span = atoi(f[4]);
            bool is_mixed = (strcmp(cur_sec_kind, "recents") == 0 || strcmp(cur_sec_kind, "pinned") == 0 || strcmp(cur_sec_kind, "mixed") == 0);
            if (!is_mixed) span = 1;
            if (span > cols) span = cols;
            if (col + span > cols) { row++; col = 0; }

            GtkWidget *btn = gtk_button_new_with_label(chars);
            gtk_widget_set_can_focus(btn, FALSE);
            gtk_widget_set_hexpand(btn, TRUE);
            if (strcmp(kind, "emoji") == 0) {
                gtk_widget_add_css_class(btn, "emocon-cell");
                if (is_mixed) {
                    gtk_widget_add_css_class(btn, "emocon-recent-emoji");
                    gtk_widget_add_css_class(btn, "emocon-recent-tile");
                    gtk_widget_set_size_request(btn, 46, 44);
                } else {
                    gtk_widget_set_size_request(btn, 46, 46);
                }
            } else if (strcmp(kind, "symbol") == 0) {
                gtk_widget_add_css_class(btn, "emocon-symcell");
                if (is_mixed) gtk_widget_add_css_class(btn, "emocon-recent-tile");
                gtk_widget_set_size_request(btn, 46, 44);
            } else {
                gtk_widget_add_css_class(btn, "emocon-kaocell");
                if (is_mixed) {
                    gtk_widget_add_css_class(btn, "emocon-recent-kao");
                    gtk_widget_add_css_class(btn, "emocon-recent-tile");
                }
                gtk_widget_set_size_request(btn, span * 46, is_mixed ? 44 : 38);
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

            CellData *cd = g_new0(CellData, 1);
            cd->ctx = ctx;
            cd->kind = g_strdup(kind);
            cd->val_id = g_strdup(val_id);
            cd->chars = g_strdup(chars);
            cd->hover = g_strdup(hover);
            g_signal_connect_data(btn, "clicked", G_CALLBACK(on_cell_clicked), cd, cell_data_free, 0);

            GtkGesture *rc = gtk_gesture_click_new();
            gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rc), 3);
            g_signal_connect(rc, "pressed", G_CALLBACK(on_cell_right_click), cd);
            gtk_widget_add_controller(btn, GTK_EVENT_CONTROLLER(rc));

            GtkEventController *mot = gtk_event_controller_motion_new();
            g_signal_connect(mot, "enter", G_CALLBACK(on_cell_enter), cd);
            g_signal_connect(mot, "leave", G_CALLBACK(on_cell_leave), cd);
            gtk_widget_add_controller(btn, mot);

            gtk_grid_attach(GTK_GRID(cur_grid), btn, col, row, span, 1);
            col += span;
            if (col > max_col) max_col = col;
        }
    }
    if (cur_grid && max_col > 0 && max_col < cols) {
        for (int c = max_col; c < cols; c++) {
            GtkWidget *sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
            gtk_widget_set_hexpand(sp, TRUE);
            gtk_grid_attach(GTK_GRID(cur_grid), sp, c, 0, 1, 1);
        }
    }
}

/* ---- Scroll preservation helpers ---- */

typedef struct { GtkAdjustment *adj; double val; } ScrollRestore;

static gboolean restore_scroll_idle(gpointer data) {
    ScrollRestore *sr = (ScrollRestore *)data;
    double max_v = fmax(0.0, gtk_adjustment_get_upper(sr->adj) - gtk_adjustment_get_page_size(sr->adj));
    gtk_adjustment_set_value(sr->adj, fmin(sr->val, max_v));
    g_free(sr);
    return G_SOURCE_REMOVE;
}

typedef struct { AppCtx *ctx; double old_val; int old_recents_h; } RecentsScrollFix;

static gboolean fix_recents_scroll_cb(gpointer data) {
    RecentsScrollFix *fix = (RecentsScrollFix *)data;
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

static void apply_recents_buf(AppCtx *ctx, char *buf) {
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
    double old_v = adj ? gtk_adjustment_get_value(adj) : 0.0;
    int old_h = gtk_widget_get_height(ctx->recents_box);
    if (old_h > 0) gtk_widget_set_size_request(ctx->recents_box, -1, old_h);
    emocon_clear_box(ctx->recents_box);
    populate_sections_from_buf(ctx, buf, ctx->recents_box, NULL);
    RecentsScrollFix *fix = g_new0(RecentsScrollFix, 1);
    fix->ctx = ctx; fix->old_val = old_v; fix->old_recents_h = old_h;
    g_idle_add(fix_recents_scroll_cb, fix);
}

static void apply_view_buf(AppCtx *ctx, char *buf, bool preserve_scroll) {
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
    double saved_v = (preserve_scroll && adj) ? gtk_adjustment_get_value(adj) : 0.0;
    emocon_clear_box(ctx->recents_box);
    emocon_clear_box(ctx->main_box);
    if (ctx->section_widgets) g_hash_table_remove_all(ctx->section_widgets);
    populate_sections_from_buf(ctx, buf, ctx->recents_box, ctx->main_box);
    if (preserve_scroll && adj && saved_v > 0.0) {
        ScrollRestore *sr1 = g_new0(ScrollRestore, 1);
        sr1->adj = adj; sr1->val = saved_v;
        g_idle_add(restore_scroll_idle, sr1);
        ScrollRestore *sr2 = g_new0(ScrollRestore, 1);
        sr2->adj = adj; sr2->val = saved_v;
        g_timeout_add(35, restore_scroll_idle, sr2);
    } else if (!preserve_scroll && adj) {
        gtk_adjustment_set_value(adj, 0.0);
    }
}

/* ---- Chip bar, tabs, categories, search ---- */

static void on_chip_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *cname = (const char *)g_object_get_data(G_OBJECT(btn), "chip_name");
    if (!cname) return;
    for (GtkWidget *c = gtk_widget_get_first_child(ctx->chip_box); c; c = gtk_widget_get_next_sibling(c)) {
        GtkWidget *ind = (GtkWidget *)g_object_get_data(G_OBJECT(c), "chip_ind");
        if (c == GTK_WIDGET(btn)) {
            gtk_widget_add_css_class(c, "active");
            if (ind) gtk_widget_remove_css_class(ind, "inactive");
        } else {
            gtk_widget_remove_css_class(c, "active");
            if (ind) gtk_widget_add_css_class(ind, "inactive");
        }
    }
    if (!ctx->section_widgets) return;
    GtkWidget *hdr = (GtkWidget *)g_hash_table_lookup(ctx->section_widgets, cname);
    if (!hdr) return;
    graphene_point_t pt;
    if (gtk_widget_compute_point(hdr, ctx->content_box, &GRAPHENE_POINT_INIT(0.0f, 0.0f), &pt)) {
        GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
        if (adj) {
            double max_v = fmax(0.0, gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj));
            double target = fmax(0.0, fmin(max_v, (double)pt.y - 4.0));
            gtk_adjustment_set_value(adj, target);
        }
    }
}

static void on_chip_scroll_left(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    GtkAdjustment *hadj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(ctx->chip_scroll));
    if (hadj) gtk_adjustment_set_value(hadj, fmax(0.0, gtk_adjustment_get_value(hadj) - 160.0));
}

static void on_chip_scroll_right(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    GtkAdjustment *hadj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(ctx->chip_scroll));
    if (hadj) {
        double max_v = fmax(0.0, gtk_adjustment_get_upper(hadj) - gtk_adjustment_get_page_size(hadj));
        gtk_adjustment_set_value(hadj, fmin(max_v, gtk_adjustment_get_value(hadj) + 160.0));
    }
}

static gboolean on_chip_wheel_scroll(GtkEventControllerScroll *ctrl, double dx, double dy, gpointer data) {
    (void)ctrl;
    AppCtx *ctx = (AppCtx *)data;
    GtkAdjustment *hadj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(ctx->chip_scroll));
    if (!hadj) return FALSE;
    double delta = (fabs(dx) > 0.001) ? dx : dy;
    if (fabs(delta) < 0.001) return FALSE;
    double max_v = fmax(0.0, gtk_adjustment_get_upper(hadj) - gtk_adjustment_get_page_size(hadj));
    double next = fmax(0.0, fmin(max_v, gtk_adjustment_get_value(hadj) + delta * 60.0));
    gtk_adjustment_set_value(hadj, next);
    return TRUE;
}

static void apply_chips_buf(AppCtx *ctx, char *buf) {
    if (!ctx->chip_box) return;
    emocon_clear_box(ctx->chip_box);
    int idx = 0;
    char *sp = NULL;
    for (char *line = strtok_r(buf, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
        if (!*line) continue;
        GtkWidget *b = gtk_button_new();
        gtk_widget_add_css_class(b, "emocon-chipbtn");
        if (idx == 0) gtk_widget_add_css_class(b, "active");
        gtk_widget_set_can_focus(b, FALSE);
        GtkWidget *ov = gtk_overlay_new();
        GtkWidget *lbl = gtk_label_new(line);
        gtk_widget_set_halign(lbl, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(lbl, GTK_ALIGN_CENTER);
        gtk_overlay_set_child(GTK_OVERLAY(ov), lbl);
        GtkWidget *ind = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(ind, "emocon-chipindicator");
        gtk_widget_set_size_request(ind, 18, 2);
        gtk_widget_set_halign(ind, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(ind, GTK_ALIGN_END);
        if (idx > 0) gtk_widget_add_css_class(ind, "inactive");
        gtk_overlay_add_overlay(GTK_OVERLAY(ov), ind);
        gtk_button_set_child(GTK_BUTTON(b), ov);
        g_object_set_data_full(G_OBJECT(b), "chip_name", g_strdup(line), g_free);
        g_object_set_data(G_OBJECT(b), "chip_ind", ind);
        g_signal_connect(b, "clicked", G_CALLBACK(on_chip_clicked), ctx);
        gtk_box_append(GTK_BOX(ctx->chip_box), b);
        idx++;
    }
    GtkAdjustment *hadj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(ctx->chip_scroll));
    if (hadj) gtk_adjustment_set_value(hadj, 0.0);
}

void emocon_update_tab_indicators(AppCtx *ctx) {
    for (int i = 0; i < 3; i++) {
        const char *pn = (const char *)g_object_get_data(G_OBJECT(ctx->tab_btns[i]), "page");
        bool active = (!ctx->in_settings && strcmp(pn, ctx->page) == 0);
        if (active) {
            gtk_widget_add_css_class(ctx->tab_btns[i], "active");
            if (ctx->tab_inds[i]) gtk_widget_remove_css_class(ctx->tab_inds[i], "inactive");
        } else {
            gtk_widget_remove_css_class(ctx->tab_btns[i], "active");
            if (ctx->tab_inds[i]) gtk_widget_add_css_class(ctx->tab_inds[i], "inactive");
        }
    }
}

void emocon_update_cat_indicators(AppCtx *ctx) {
    for (int i = 0; i < 6; i++) {
        bool active = (strcmp(EMOJI_CATS[i], ctx->active_cat) == 0);
        if (ctx->cat_btns[i]) {
            if (active) gtk_widget_add_css_class(ctx->cat_btns[i], "active");
            else gtk_widget_remove_css_class(ctx->cat_btns[i], "active");
        }
        if (ctx->cat_inds[i]) {
            if (active) gtk_widget_remove_css_class(ctx->cat_inds[i], "inactive");
            else gtk_widget_add_css_class(ctx->cat_inds[i], "inactive");
        }
    }
}

static void on_tab_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *name = (const char *)g_object_get_data(G_OBJECT(btn), "page");
    snprintf(ctx->page, sizeof(ctx->page), "%s", name);
    ctx->in_settings = false;
    emocon_dismiss_action_sheet(ctx);
    gtk_widget_remove_css_class(ctx->settings_btn, "active");
    gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), "main");
    bool is_emoji = (strcmp(name, "emoji") == 0);
    gtk_widget_set_visible(ctx->cat_bar, is_emoji);
    gtk_widget_set_visible(ctx->chip_bar, !is_emoji);
    gtk_widget_set_visible(ctx->search_entry, TRUE);
    emocon_update_tab_indicators(ctx);
    if (!is_emoji) emocon_request_chips(ctx, name);
    emocon_request_view(ctx, false);
}

static void on_cat_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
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
    const char *t = gtk_editable_get_text(ed);
    bool has = (t && t[0] != '\0');
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_SECONDARY, has ? "edit-clear-symbolic" : NULL);
    gtk_entry_set_icon_activatable(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_SECONDARY, has);
    snprintf(ctx->query, sizeof(ctx->query), "%s", t ? t : "");
    if (ctx->search_debounce_id) {
        g_source_remove(ctx->search_debounce_id);
        ctx->search_debounce_id = 0;
    }
    if (!has) {
        emocon_request_view(ctx, false);
    } else {
        ctx->search_debounce_id = g_timeout_add(35, search_debounce_cb, ctx);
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

/* ---- Window geometry, multi-monitor placement, keyboard shortcuts ---- */

static void save_window_geometry(AppCtx *ctx) {
    if (ctx->xid) {
        int wx = 0, wy = 0;
        if (emocon_x11_get_window_pos(ctx->xid, &wx, &wy)) {
            char pbuf[48];
            snprintf(pbuf, sizeof(pbuf), "%d,%d", wx, wy);
            emocon_set_setting(ctx, "window_pos", pbuf);
            ctx->saved_x = wx; ctx->saved_y = wy; ctx->has_saved_pos = true;
            ctx->last_x = wx; ctx->last_y = wy;
        }
    }
    if (ctx->panel_w >= 300 && ctx->panel_h >= 300) {
        char sbuf[48];
        snprintf(sbuf, sizeof(sbuf), "%d,%d", ctx->panel_w, ctx->panel_h);
        emocon_set_setting(ctx, "window_size", sbuf);
        ctx->last_saved_w = ctx->panel_w;
        ctx->last_saved_h = ctx->panel_h;
    }
}

void emocon_quit(AppCtx *ctx) {
    if (!ctx->running) return;
    save_window_geometry(ctx);
    ctx->running = false;
    g_main_context_wakeup(NULL);
}

static void on_close_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    emocon_quit((AppCtx *)data);
}

static gboolean on_key_pressed(GtkEventControllerKey *ctrl, guint keyval, guint keycode, GdkModifierType state, gpointer data) {
    (void)ctrl; (void)keycode;
    AppCtx *ctx = (AppCtx *)data;
    if ((state & GDK_CONTROL_MASK) && (keyval == GDK_KEY_q || keyval == GDK_KEY_Q)) {
        emocon_quit(ctx);
        return TRUE;
    }
    if (keyval == GDK_KEY_Escape) {
        if (ctx->sheet_revealer && gtk_revealer_get_reveal_child(GTK_REVEALER(ctx->sheet_revealer))) {
            emocon_dismiss_action_sheet(ctx);
            return TRUE;
        }
        if (ctx->in_settings) {
            emocon_on_settings_toggle(NULL, ctx);
            return TRUE;
        }
        if (ctx->query[0] != '\0') {
            gtk_editable_set_text(GTK_EDITABLE(ctx->search_entry), "");
            ctx->search_active = true;
            gtk_widget_grab_focus(ctx->search_entry);
            return TRUE;
        }
        GtkWidget *search_del = GTK_WIDGET(gtk_editable_get_delegate(GTK_EDITABLE(ctx->search_entry)));
        bool in_search = (ctx->search_active
            || gtk_widget_has_focus(ctx->search_entry)
            || (search_del && gtk_widget_has_focus(search_del)));
        if (in_search) {
            gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
            ctx->search_active = false;
            return TRUE;
        }
        emocon_quit(ctx);
        return TRUE;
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

static gboolean on_window_tick(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->running || !ctx->win || !gtk_widget_get_visible(ctx->win)) return G_SOURCE_CONTINUE;
    if (!ctx->xid) ctx->xid = get_window_xid(ctx);
    int w = gtk_widget_get_width(ctx->win);
    int h = gtk_widget_get_height(ctx->win);
    bool changed = false;
    if (w >= 300 && h >= 300 && (w != ctx->panel_w || h != ctx->panel_h)) {
        ctx->panel_w = w; ctx->panel_h = h;
        changed = true;
        uint64_t packed = emocon_blood_grid_cols((uint64_t)w);
        int ec = (int)((packed >> 16) & 0xFF);
        int kc = (int)((packed >> 8) & 0xFF);
        int sc = (int)(packed & 0xFF);
        if (ec != ctx->emoji_cols || kc != ctx->kao_cols || sc != ctx->sym_cols) {
            ctx->emoji_cols = ec; ctx->kao_cols = kc; ctx->sym_cols = sc;
            emocon_request_view(ctx, true);
        }
    }
    if (ctx->xid && ctx->pos_settled && !ctx->restoring_focus) {
        int wx = 0, wy = 0;
        if (emocon_x11_get_window_pos(ctx->xid, &wx, &wy)) {
            if (wx != ctx->last_x || wy != ctx->last_y) {
                ctx->last_x = wx; ctx->last_y = wy;
                changed = true;
            }
        }
    }
    if (changed) {
        ctx->settle_ticks = 1;
    } else if (ctx->settle_ticks > 0) {
        ctx->settle_ticks++;
        if (ctx->settle_ticks >= 2) {
            ctx->settle_ticks = 0;
            if (ctx->panel_w != ctx->last_saved_w || ctx->panel_h != ctx->last_saved_h) {
                char sbuf[48];
                snprintf(sbuf, sizeof(sbuf), "%d,%d", ctx->panel_w, ctx->panel_h);
                emocon_set_setting(ctx, "window_size", sbuf);
                ctx->last_saved_w = ctx->panel_w;
                ctx->last_saved_h = ctx->panel_h;
            }
            if (ctx->pos_settled && (!ctx->has_saved_pos || ctx->last_x != ctx->saved_x || ctx->last_y != ctx->saved_y)) {
                char pbuf[48];
                snprintf(pbuf, sizeof(pbuf), "%d,%d", ctx->last_x, ctx->last_y);
                emocon_set_setting(ctx, "window_pos", pbuf);
                ctx->saved_x = ctx->last_x;
                ctx->saved_y = ctx->last_y;
                ctx->has_saved_pos = true;
            }
        }
    }
    return G_SOURCE_CONTINUE;
}

static bool find_gdk_monitor_for_point(int px, int py, GdkRectangle *out) {
    GdkDisplay *disp = gdk_display_get_default();
    if (!disp) return false;
    GListModel *mons = gdk_display_get_monitors(disp);
    if (!mons) return false;
    guint n = g_list_model_get_n_items(mons);
    if (n == 0) return false;
    GdkRectangle best = {0, 0, 0, 0};
    for (guint i = 0; i < n; i++) {
        GdkMonitor *m = GDK_MONITOR(g_list_model_get_item(mons, i));
        if (!m) continue;
        GdkRectangle g;
        gdk_monitor_get_geometry(m, &g);
        g_object_unref(m);
        if (i == 0) best = g;
        if (px >= g.x && px < g.x + g.width && py >= g.y && py < g.y + g.height) {
            best = g;
            break;
        }
    }
    if (best.width <= 0 || best.height <= 0) return false;
    if (out) *out = best;
    return true;
}

static bool clamp_to_gdk_monitor(int x, int y, int w, int h, int *out_x, int *out_y) {
    GdkRectangle best;
    if (!find_gdk_monitor_for_point(x + w / 2, y + h / 2, &best)) return false;
    int min_x = best.x + 12, min_y = best.y + 12;
    int max_x = best.x + best.width - w - 12;
    int max_y = best.y + best.height - h - 12;
    if (max_x < min_x) max_x = min_x;
    if (max_y < min_y) max_y = min_y;
    if (x < min_x) x = min_x;
    if (x > max_x) x = max_x;
    if (y < min_y) y = min_y;
    if (y > max_y) y = max_y;
    *out_x = x; *out_y = y;
    return true;
}

static bool compute_initial_pos(AppCtx *ctx, int *out_x, int *out_y) {
    if (strcmp(ctx->placement_mode, "remember") == 0 && ctx->has_saved_pos) {
        int cx = ctx->saved_x, cy = ctx->saved_y;
        clamp_to_gdk_monitor(cx, cy, ctx->panel_w, ctx->panel_h, &cx, &cy);
        *out_x = cx; *out_y = cy;
        return true;
    }
    int px = 0, py = 0, mx = 0, my = 0, mw = 0, mh = 0;
    bool got_mon = emocon_bridge_get_pointer_monitor(&px, &py, &mx, &my, &mw, &mh);

    if (strcmp(ctx->placement_mode, "center") == 0) {
        GdkRectangle mon;
        if (ctx->has_saved_pos
            && find_gdk_monitor_for_point(ctx->saved_x + ctx->panel_w / 2, ctx->saved_y + ctx->panel_h / 2, &mon)) {
            *out_x = mon.x + (mon.width - ctx->panel_w) / 2;
            *out_y = mon.y + (int)((mon.height - ctx->panel_h) * 0.38);
            return true;
        }
        if (got_mon && mw > 0 && mh > 0) {
            *out_x = mx + (mw - ctx->panel_w) / 2;
            *out_y = my + (int)((mh - ctx->panel_h) * 0.38);
            return true;
        }
        bool ok = (emocon_x11_get_pointer_pos(&px, &py) && (px != 0 || py != 0))
            ? find_gdk_monitor_for_point(px, py, &mon) : false;
        if (!ok) ok = find_gdk_monitor_for_point(0, 0, &mon);
        if (ok) {
            *out_x = mon.x + (mon.width - ctx->panel_w) / 2;
            *out_y = mon.y + (int)((mon.height - ctx->panel_h) * 0.38);
            return true;
        }
        return false;
    }

    if (!(got_mon && mw > 0 && mh > 0)) {
        GdkRectangle mon;
        if (emocon_x11_get_pointer_pos(&px, &py) && (px != 0 || py != 0)
            && find_gdk_monitor_for_point(px, py, &mon)) {
            mx = mon.x; my = mon.y; mw = mon.width; mh = mon.height;
            got_mon = true;
        }
    }
    if (got_mon && mw > 0 && mh > 0) {
        int tx = px - ctx->panel_w / 2;
        int ty = (py + 18 + ctx->panel_h + 12 <= my + mh) ? (py + 18) : (py - ctx->panel_h - 18);
        if (tx < mx + 12) tx = mx + 12;
        if (tx > mx + mw - ctx->panel_w - 12) tx = mx + mw - ctx->panel_w - 12;
        if (ty < my + 12) ty = my + 12;
        if (ty > my + mh - ctx->panel_h - 12) ty = my + mh - ctx->panel_h - 12;
        *out_x = tx; *out_y = ty;
        return true;
    }
    return false;
}

static void write_next_pos_hint(int x, int y) {
    const char *cfg = g_get_user_config_dir();
    if (!cfg || !*cfg) return;
    char dir[512], path[576];
    snprintf(dir, sizeof(dir), "%s/emocon", cfg);
    g_mkdir_with_parents(dir, 0755);
    snprintf(path, sizeof(path), "%s/next_pos.json", dir);
    FILE *fp = fopen(path, "w");
    if (fp) {
        fprintf(fp, "{\"x\":%d,\"y\":%d}\n", x, y);
        fclose(fp);
    }
}

static gboolean reinforce_initial_pos_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->xid && ctx->has_init_target) {
        emocon_x11_move_window(ctx->xid, ctx->init_tx, ctx->init_ty);
        ctx->last_x = ctx->init_tx;
        ctx->last_y = ctx->init_ty;
    }
    ctx->pos_settled = true;
    return G_SOURCE_REMOVE;
}

static void on_window_realize(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    unsigned long xid = get_window_xid(ctx);
    if (xid) {
        ctx->xid = xid;
        int tx = 0, ty = 0;
        if (compute_initial_pos(ctx, &tx, &ty)) {
            ctx->init_tx = tx; ctx->init_ty = ty;
            ctx->has_init_target = true;
            write_next_pos_hint(tx, ty);
            emocon_x11_set_position_hint(xid, tx, ty, ctx->panel_w, ctx->panel_h, 320, 340);
        }
    }
}

static gboolean on_window_close_request(GtkWindow *w, gpointer data) {
    (void)w;
    emocon_quit((AppCtx *)data);
    return FALSE;
}

static void on_window_map(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    emocon_ibus_init();
    unsigned long xid = get_window_xid(ctx);
    if (xid) {
        ctx->xid = xid;
        emocon_x11_set_window_states(xid, ctx->always_on_top, true);
        emocon_x11_set_accept_input(xid, ctx->search_active);
        if (!ctx->pos_applied) {
            ctx->pos_applied = true;
            if (!ctx->has_init_target) {
                int tx = 0, ty = 0;
                if (compute_initial_pos(ctx, &tx, &ty)) {
                    ctx->init_tx = tx; ctx->init_ty = ty;
                    ctx->has_init_target = true;
                    write_next_pos_hint(tx, ty);
                }
            }
            if (ctx->has_init_target) {
                emocon_x11_set_position_hint(xid, ctx->init_tx, ctx->init_ty, ctx->panel_w, ctx->panel_h, 320, 340);
                emocon_x11_move_window(xid, ctx->init_tx, ctx->init_ty);
                ctx->last_x = ctx->init_tx; ctx->last_y = ctx->init_ty;
                g_timeout_add(70, reinforce_initial_pos_cb, ctx);
            } else {
                ctx->pos_settled = true;
            }
        }
    }
}

static void on_css_changed(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent ev, gpointer data) {
    (void)m; (void)f; (void)o;
    AppCtx *ctx = (AppCtx *)data;
    if (ev == G_FILE_MONITOR_EVENT_CHANGED || ev == G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT) {
        gtk_css_provider_load_from_path(ctx->css_provider, ctx->css_path);
    }
}

/* ---- FFI entry points driven by Blood's main loop ---- */

uint64_t emocon_host_open(
    const uint8_t *css_path, size_t css_path_len,
    const uint8_t *query, size_t query_len,
    const uint8_t *config_kv, size_t config_kv_len)
{
    if (getenv("DISPLAY")) {
        setenv("GDK_BACKEND", "x11", 0);
        unsetenv("EGL_PLATFORM");
    }
    adw_init();

    AppCtx *ctx = g_new0(AppCtx, 1);
    ctx->css_path = g_strndup((const char *)css_path, css_path_len);
    ctx->initial_query = g_strndup((const char *)query, query_len);
    ctx->running = true;
    g_queue_init(&ctx->cmd_queue);
    snprintf(ctx->page, sizeof(ctx->page), "emoji");
    snprintf(ctx->active_cat, sizeof(ctx->active_cat), "%s", EMOJI_CATS[0]);
    ctx->section_widgets = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    char *kv = g_strndup((const char *)config_kv, config_kv_len);
    emocon_parse_config_kv(ctx, kv);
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
    adw_window_set_content(ADW_WINDOW(ctx->win), panel);

    /* Draggable title row */
    GtkWidget *handle = gtk_window_handle_new();
    GtkWidget *trow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(trow, 14);
    gtk_widget_set_margin_end(trow, 10);
    gtk_widget_set_margin_top(trow, 10);
    gtk_widget_set_margin_bottom(trow, 4);
    GtkWidget *title = gtk_label_new("Emocon");
    gtk_widget_add_css_class(title, "emocon-title");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_widget_set_hexpand(title, TRUE);
    gtk_box_append(GTK_BOX(trow), title);

    ctx->settings_btn = emocon_make_vector_btn("emocon-closebtn", 26, 16, emocon_draw_title_gear, NULL);
    g_signal_connect(ctx->settings_btn, "clicked", G_CALLBACK(emocon_on_settings_toggle), ctx);
    gtk_box_append(GTK_BOX(trow), ctx->settings_btn);

    GtkWidget *close_btn = emocon_make_vector_btn("emocon-closebtn", 26, 16, emocon_draw_title_close, NULL);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_close_clicked), ctx);
    gtk_box_append(GTK_BOX(trow), close_btn);
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(handle), trow);
    gtk_box_append(GTK_BOX(panel), handle);

    /* Persistent top bar: Emoji | Kaomoji | Symbols */
    GtkWidget *tabs = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(tabs, "emocon-tabstrip");
    gtk_widget_set_margin_start(tabs, 14);
    gtk_widget_set_margin_end(tabs, 14);
    gtk_box_set_homogeneous(GTK_BOX(tabs), TRUE);
    const char *pnames[3] = { "emoji", "kaomoji", "symbols" };
    const char *plabels[3] = { "Emoji", "Kaomoji", "Symbols" };
    for (int i = 0; i < 3; i++) {
        GtkWidget *b = gtk_button_new();
        gtk_widget_add_css_class(b, "emocon-toptab");
        if (i == 0) gtk_widget_add_css_class(b, "active");
        gtk_widget_set_can_focus(b, FALSE);
        GtkWidget *ov = gtk_overlay_new();
        GtkWidget *lbl = gtk_label_new(plabels[i]);
        gtk_widget_add_css_class(lbl, "emocon-toptab-label");
        gtk_widget_set_halign(lbl, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(lbl, GTK_ALIGN_CENTER);
        gtk_overlay_set_child(GTK_OVERLAY(ov), lbl);
        GtkWidget *ind = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(ind, "emocon-tabindicator");
        gtk_widget_set_size_request(ind, 24, 2);
        gtk_widget_set_halign(ind, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(ind, GTK_ALIGN_END);
        if (i != 0) gtk_widget_add_css_class(ind, "inactive");
        gtk_overlay_add_overlay(GTK_OVERLAY(ov), ind);
        gtk_button_set_child(GTK_BUTTON(b), ov);
        g_object_set_data(G_OBJECT(b), "page", (gpointer)pnames[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_tab_clicked), ctx);
        ctx->tab_btns[i] = b;
        ctx->tab_inds[i] = ind;
        gtk_box_append(GTK_BOX(tabs), b);
    }
    gtk_box_append(GTK_BOX(panel), tabs);

    /* Emoji category bar (16x16 Cairo vector icons) */
    ctx->cat_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(ctx->cat_bar, "emocon-toolstrip");
    gtk_widget_set_margin_start(ctx->cat_bar, 14);
    gtk_widget_set_margin_end(ctx->cat_bar, 14);
    gtk_box_set_homogeneous(GTK_BOX(ctx->cat_bar), TRUE);
    for (int i = 0; i < 6; i++) {
        GtkWidget *b = gtk_button_new();
        gtk_widget_add_css_class(b, "emocon-tab");
        if (i == 0) gtk_widget_add_css_class(b, "active");
        gtk_widget_set_can_focus(b, FALSE);
        gtk_widget_set_tooltip_text(b, EMOJI_CATS[i]);
        GtkWidget *ov = gtk_overlay_new();
        GtkWidget *icon = gtk_drawing_area_new();
        gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(icon), 16);
        gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(icon), 16);
        gtk_widget_set_halign(icon, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(icon), emocon_draw_cat_icon, GINT_TO_POINTER(i), NULL);
        gtk_overlay_set_child(GTK_OVERLAY(ov), icon);
        GtkWidget *ind = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(ind, "emocon-tabindicator");
        gtk_widget_set_size_request(ind, 18, 2);
        gtk_widget_set_halign(ind, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(ind, GTK_ALIGN_END);
        if (i != 0) gtk_widget_add_css_class(ind, "inactive");
        gtk_overlay_add_overlay(GTK_OVERLAY(ov), ind);
        gtk_button_set_child(GTK_BUTTON(b), ov);
        g_object_set_data(G_OBJECT(b), "cat", (gpointer)EMOJI_CATS[i]);
        g_signal_connect(b, "clicked", G_CALLBACK(on_cat_clicked), ctx);
        ctx->cat_btns[i] = b;
        ctx->cat_inds[i] = ind;
        gtk_box_append(GTK_BOX(ctx->cat_bar), b);
    }
    gtk_box_append(GTK_BOX(panel), ctx->cat_bar);

    /* Scrollable category chip bar for Kaomoji & Symbols */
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

    GtkWidget *c_right = emocon_make_vector_btn("emocon-scrollbtn", 24, 12, emocon_draw_chevron, GINT_TO_POINTER(1));
    g_signal_connect(c_right, "clicked", G_CALLBACK(on_chip_scroll_right), ctx);
    gtk_box_append(GTK_BOX(ctx->chip_bar), c_right);
    GtkEventController *chip_wheel = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    gtk_event_controller_set_propagation_phase(chip_wheel, GTK_PHASE_CAPTURE);
    g_signal_connect(chip_wheel, "scroll", G_CALLBACK(on_chip_wheel_scroll), ctx);
    gtk_widget_add_controller(ctx->chip_bar, chip_wheel);
    gtk_widget_set_visible(ctx->chip_bar, FALSE);
    gtk_box_append(GTK_BOX(panel), ctx->chip_bar);

    /* Search entry */
    ctx->search_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ctx->search_entry), "Search emojis, kaomoji, symbols");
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
    gtk_widget_set_vexpand(ctx->stack, TRUE);
    ctx->scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(ctx->scroll), GTK_POLICY_EXTERNAL, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(ctx->scroll), FALSE);
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(ctx->scroll), 280);
    gtk_widget_add_css_class(ctx->scroll, "emocon-scroll");
    ctx->content_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_margin_bottom(ctx->content_box, 20);
    ctx->recents_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    ctx->main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(ctx->content_box), ctx->recents_box);
    gtk_box_append(GTK_BOX(ctx->content_box), ctx->main_box);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(ctx->scroll), ctx->content_box);

    ctx->settings_scroll = emocon_build_settings_view(ctx);
    gtk_stack_add_named(GTK_STACK(ctx->stack), emocon_wrap_with_thin_scrollbar(ctx, ctx->scroll), "main");
    gtk_stack_add_named(GTK_STACK(ctx->stack), emocon_wrap_with_thin_scrollbar(ctx, ctx->settings_scroll), "settings");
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
    ctx->footer_label = gtk_label_new("Right-click for tones, tags & pin");
    gtk_widget_add_css_class(ctx->footer_label, "emocon-footer-label");
    gtk_label_set_xalign(GTK_LABEL(ctx->footer_label), 0.0f);
    gtk_widget_set_hexpand(ctx->footer_label, TRUE);
    gtk_label_set_ellipsize(GTK_LABEL(ctx->footer_label), PANGO_ELLIPSIZE_END);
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

    g_signal_connect(ctx->win, "realize", G_CALLBACK(on_window_realize), ctx);
    g_signal_connect(ctx->win, "map", G_CALLBACK(on_window_map), ctx);
    g_signal_connect(ctx->win, "close-request", G_CALLBACK(on_window_close_request), ctx);
    g_timeout_add(120, on_window_tick, ctx);

    if (ctx->initial_query && ctx->initial_query[0]) {
        gtk_editable_set_text(GTK_EDITABLE(ctx->search_entry), ctx->initial_query);
        if (ctx->search_debounce_id) {
            g_source_remove(ctx->search_debounce_id);
            ctx->search_debounce_id = 0;
        }
    }
    emocon_request_view(ctx, false);
    gtk_window_present(GTK_WINDOW(ctx->win));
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

uint64_t emocon_host_take_cmd(uint64_t handle, uint8_t *out, size_t cap) {
    AppCtx *ctx = (AppCtx *)(uintptr_t)handle;
    if (!ctx || g_queue_is_empty(&ctx->cmd_queue)) return 0;
    char *s = (char *)g_queue_pop_head(&ctx->cmd_queue);
    if (!s) return 0;
    size_t len = strlen(s);
    if (len > cap) len = cap;
    memcpy(out, s, len);
    g_free(s);
    return (uint64_t)len;
}

void emocon_host_apply_response(
    uint64_t handle,
    const uint8_t *kind_b, size_t kind_len,
    const uint8_t *payload_b, size_t payload_len)
{
    AppCtx *ctx = (AppCtx *)(uintptr_t)handle;
    if (!ctx || !ctx->running) return;
    char kind[32];
    size_t kl = kind_len < sizeof(kind) - 1 ? kind_len : sizeof(kind) - 1;
    memcpy(kind, kind_b, kl);
    kind[kl] = '\0';
    char *buf = g_strndup((const char *)payload_b, payload_len);

    if (strcmp(kind, "VIEW") == 0) apply_view_buf(ctx, buf, false);
    else if (strcmp(kind, "VIEW_KEEP") == 0) apply_view_buf(ctx, buf, true);
    else if (strcmp(kind, "RECENTS") == 0) apply_recents_buf(ctx, buf);
    else if (strcmp(kind, "CHIPS") == 0) apply_chips_buf(ctx, buf);
    else if (strcmp(kind, "INFO") == 0) emocon_populate_item_sheet(ctx, buf);
    else if (strcmp(kind, "PIN") == 0) emocon_on_sheet_pin_result(ctx, buf[0] == '1');
    else if (strcmp(kind, "CONFIG") == 0) {
        emocon_parse_config_kv(ctx, buf);
        emocon_apply_theme(ctx);
        emocon_sync_settings_ui(ctx);
        emocon_request_view(ctx, false);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Backup imported ✓");
    }
    g_free(buf);
}

void emocon_host_close(uint64_t handle) {
    AppCtx *ctx = (AppCtx *)(uintptr_t)handle;
    if (!ctx) return;
    emocon_ibus_restore_sync();
    if (ctx->search_debounce_id) g_source_remove(ctx->search_debounce_id);
    if (ctx->css_monitor) g_object_unref(ctx->css_monitor);
    if (ctx->section_widgets) g_hash_table_destroy(ctx->section_widgets);
    g_queue_clear_full(&ctx->cmd_queue, g_free);
    if (ctx->win) gtk_window_destroy(GTK_WINDOW(ctx->win));
    g_free(ctx->css_path);
    g_free(ctx->initial_query);
    g_free(ctx);
}
