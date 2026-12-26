/* Multi-monitor window placement, Mutter move_frame handoff, and geometry persistence. */
#include "emocon_internal.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

void emocon_save_window_geometry(AppCtx *ctx) {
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

gboolean emocon_on_window_tick(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->running || !ctx->win || !gtk_widget_get_visible(ctx->win)) return G_SOURCE_CONTINUE;
    if (!ctx->xid) ctx->xid = emocon_get_window_xid(ctx);
    int w = gtk_widget_get_width(ctx->win);
    int h = gtk_widget_get_height(ctx->win);
    bool changed = false;
    if (w >= 300 && h >= 300 && (w != ctx->panel_w || h != ctx->panel_h)) {
        ctx->panel_w = w; ctx->panel_h = h;
        changed = true;
        int prev_ec = ctx->emoji_cols, prev_kc = ctx->kao_cols, prev_sc = ctx->sym_cols, prev_gc = ctx->gif_cols;
        emocon_sync_cols_for_width(ctx, w);
        if (ctx->emoji_cols != prev_ec || ctx->kao_cols != prev_kc || ctx->sym_cols != prev_sc || ctx->gif_cols != prev_gc) {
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
    *out_x = (int)emocon_blood_clamp_axis(x, w, best.x, best.width, 12);
    *out_y = (int)emocon_blood_clamp_axis(y, h, best.y, best.height, 12);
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
        *out_x = (int)emocon_blood_clamp_axis(tx, ctx->panel_w, mx, mw, 12);
        *out_y = (int)emocon_blood_clamp_axis(ty, ctx->panel_h, my, mh, 12);
        return true;
    }
    return false;
}

static void write_next_pos_hint(int x, int y) {
    const char *cfg = g_get_user_config_dir();
    if (!cfg || !*cfg) return;
    char *dir = g_build_filename(cfg, "emocon", NULL);
    g_mkdir_with_parents(dir, 0700);
    char *path = g_build_filename(dir, "next_pos.json", NULL);
    FILE *fp = g_fopen(path, "w");
    if (fp) {
        fprintf(fp, "{\"x\":%d,\"y\":%d}\n", x, y);
        fclose(fp);
    }
    g_free(path);
    g_free(dir);
}

static gboolean activate_after_map_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->activate_map_id = 0;
    if (ctx->running && ctx->win && gtk_widget_get_visible(ctx->win)) {
        unsigned long xid = emocon_get_window_xid(ctx);
        if (xid) {
            ctx->xid = xid;
            emocon_x11_set_accept_input(xid, true);
            emocon_x11_activate_window(xid, 0);
        }
        if (ctx->search_active && ctx->search_entry) {
            gtk_widget_grab_focus(ctx->search_entry);
            gtk_editable_select_region(GTK_EDITABLE(ctx->search_entry), 0, -1);
        }
    }
    return G_SOURCE_REMOVE;
}

static gboolean reinforce_initial_pos_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->reinforce_pos_id = 0;
    if (!ctx->running) return G_SOURCE_REMOVE;
    if (ctx->xid) {
        if (ctx->has_init_target) {
            emocon_x11_move_window(ctx->xid, ctx->init_tx, ctx->init_ty);
            ctx->last_x = ctx->init_tx;
            ctx->last_y = ctx->init_ty;
        }
        if (!ctx->search_active && gtk_widget_get_visible(ctx->win)) {
            emocon_x11_set_accept_input(ctx->xid, false);
        }
    }
    ctx->pos_settled = true;
    return G_SOURCE_REMOVE;
}

void emocon_prepare_show_pos(AppCtx *ctx) {
    ctx->pos_applied = false;
    ctx->pos_settled = false;
    ctx->has_init_target = false;
    int tx = 0, ty = 0;
    if (compute_initial_pos(ctx, &tx, &ty)) {
        ctx->init_tx = tx; ctx->init_ty = ty;
        ctx->has_init_target = true;
        write_next_pos_hint(tx, ty);
        if (ctx->xid) {
            emocon_x11_set_position_hint(ctx->xid, tx, ty, ctx->panel_w, ctx->panel_h, 320, 340);
        }
    }
}

void emocon_on_window_realize(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    unsigned long xid = emocon_get_window_xid(ctx);
    if (xid) {
        ctx->xid = xid;
        emocon_prepare_show_pos(ctx);
    }
}

gboolean emocon_on_window_close_request(GtkWindow *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    emocon_hide_or_quit(ctx);
    return ctx->running ? TRUE : FALSE;
}

static gboolean warm_ibus_idle_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (ctx) {
        ctx->ibus_warm_id = 0;
        ctx->ibus_warmed = true;
    }
    if (ctx && ctx->running) emocon_ibus_init();
    return G_SOURCE_REMOVE;
}

void emocon_on_window_map(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    /* Keep frame 1 non-blocking: GNOME Wayland uses the fast D-Bus bridge (lazy IBus fallback);
     * on plain X11, warm IBus once per session at low priority after first paint. */
    if (!getenv("WAYLAND_DISPLAY") && !ctx->ibus_warmed && !ctx->ibus_warm_id) {
        ctx->ibus_warm_id = g_idle_add_full(G_PRIORITY_LOW, warm_ibus_idle_cb, ctx, NULL);
    }
    if (ctx->bg_trim_id) {
        g_source_remove(ctx->bg_trim_id);
        ctx->bg_trim_id = 0;
    }
    if (!ctx->tick_id) {
        ctx->tick_id = g_timeout_add(120, emocon_on_window_tick, ctx);
    }
    unsigned long xid = emocon_get_window_xid(ctx);
    if (xid) {
        ctx->xid = xid;
        emocon_x11_set_accept_input(xid, true);
        emocon_x11_set_window_states(xid, ctx->always_on_top, true);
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
            }
            emocon_x11_activate_window(xid, 0);
            if (ctx->search_active && ctx->search_entry) {
                gtk_widget_grab_focus(ctx->search_entry);
                gtk_editable_select_region(GTK_EDITABLE(ctx->search_entry), 0, -1);
            }
            if (ctx->activate_map_id) g_source_remove(ctx->activate_map_id);
            ctx->activate_map_id = g_timeout_add(25, activate_after_map_cb, ctx);
            if (ctx->reinforce_pos_id) g_source_remove(ctx->reinforce_pos_id);
            ctx->reinforce_pos_id = g_timeout_add(120, reinforce_initial_pos_cb, ctx);
        }
    }
}
