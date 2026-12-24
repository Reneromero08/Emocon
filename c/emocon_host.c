/* Native C11 GTK4 + libadwaita host for the Blood-powered Emocon binary.
 * All catalog loading, skin-tone mapping, search, config, backup/restore, and
 * systemic 6-column layout math live in Blood (src/*.blood). */
#include "emocon_ibus.h"
#include "emocon_x11.h"

#include <adwaita.h>
#include <gdk/x11/gdkx.h>
#include <gtk/gtk.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Blood @export functions (slice ABI: ptr, size_t) */
extern uint64_t emocon_blood_grid_cols(uint64_t panel_w);
extern int32_t emocon_blood_record_recent(const uint8_t *k, size_t kl, const uint8_t *v, size_t vl);
extern int32_t emocon_blood_toggle_pin(const uint8_t *k, size_t kl, const uint8_t *v, size_t vl);
extern int32_t emocon_blood_add_snippet(const uint8_t *t, size_t tl, const uint8_t *tags, size_t tagsl);
extern int32_t emocon_blood_remove_snippet(const uint8_t *t, size_t tl);
extern int32_t emocon_blood_export_backup(const uint8_t *p, size_t pl);
extern int32_t emocon_blood_import_backup(const uint8_t *p, size_t pl);
extern int32_t emocon_blood_set_setting(const uint8_t *k, size_t kl, const uint8_t *v, size_t vl);
extern int32_t emocon_blood_set_custom_tags(const uint8_t *h, size_t hl, const uint8_t *t, size_t tl);
extern uint64_t emocon_blood_get_config_kv(uint8_t *out, size_t cap);
extern uint64_t emocon_blood_get_chips(const uint8_t *d, size_t dl, const uint8_t *p, size_t pl, uint8_t *out, size_t cap);
extern uint64_t emocon_blood_get_item_info(const uint8_t *d, size_t dl, const uint8_t *k, size_t kl, const uint8_t *v, size_t vl, uint8_t *out, size_t cap);
extern uint64_t emocon_blood_get_recents_view(const uint8_t *d, size_t dl, uint8_t *out, size_t cap);
extern uint64_t emocon_blood_get_view(
    const uint8_t *d, size_t dl,
    const uint8_t *p, size_t pl,
    const uint8_t *c, size_t cl,
    const uint8_t *q, size_t ql,
    uint8_t *out, size_t cap);

#define VIEW_BUF_CAP (512 * 1024)

static const char *EMOJI_CATS[6] = {
    "Smiley faces and animals",
    "People",
    "Celebrations and objects",
    "Food and plants",
    "Transportation and places",
    "Symbols"
};
static const char *EMOJI_CAT_GLYPHS[6] = { "☺", "👥", "🎁", "🍕", "🚗", "♡" };

typedef struct {
    char *data_dir;
    char *css_path;
    char *initial_query;

    AdwApplication *app;
    GtkWidget *win;
    GtkCssProvider *css_provider;
    GFileMonitor *css_monitor;

    GtkWidget *tab_btns[3];
    GtkWidget *tab_inds[3];
    GtkWidget *cat_bar;
    GtkWidget *cat_btns[6];
    GtkWidget *cat_inds[6];
    GtkWidget *chip_bar;
    GtkWidget *chip_scroll;
    GtkWidget *chip_box;
    GtkWidget *search_entry;
    GtkWidget *tone_bar;
    GtkWidget *tone_areas[6];
    GtkWidget *settings_tone_areas[6];
    GtkWidget *scroll;
    GtkWidget *content_box;
    GtkWidget *recents_box;
    GtkWidget *main_box;
    GHashTable *section_widgets;
    GtkWidget *sheet_revealer;
    GtkWidget *sheet_card;
    GtkWidget *sheet_tags_entry;
    GtkWidget *sheet_add_text_entry;
    GtkWidget *sheet_add_tags_entry;
    char sheet_kind[32];
    char sheet_val_id[256];
    char sheet_chars[256];
    char sheet_hover[256];
    GtkWidget *footer_label;
    GtkWidget *settings_btn;

    /* Settings view */
    GtkWidget *stack;
    GtkWidget *settings_scroll;
    GtkWidget *theme_btns[3];
    GtkWidget *place_btns[3];
    GtkWidget *limit_btns[4];
    GtkWidget *sw_expand;
    GtkWidget *sw_close_on_pick;
    GtkWidget *sw_always_on_top;
    bool syncing_settings;

    /* Runtime state */
    char page[32];
    char active_cat[64];
    char query[256];
    char theme[16];
    char placement_mode[16];
    bool is_dark;
    bool recents_expanded;
    bool close_on_pick;
    bool always_on_top;
    bool in_settings;
    int recent_limit;
    int tone_index;
    int panel_w;
    int panel_h;
    int saved_x;
    int saved_y;
    bool has_saved_pos;
    int last_x;
    int last_y;
    int last_saved_w;
    int last_saved_h;
    int settle_ticks;
    int emoji_cols;
    int kao_cols;
    int sym_cols;
    unsigned long xid;
    bool search_active;
    bool restoring_focus;
    bool pos_applied;
    bool pos_settled;
    int init_tx;
    int init_ty;
    bool has_init_target;
    int pre_unmap_x;
    int pre_unmap_y;
    bool has_pre_unmap_pos;

    uint8_t *view_buf;
} AppCtx;

static void rebuild_view(AppCtx *ctx, bool preserve_scroll);
static void rebuild_recents_in_place(AppCtx *ctx);
static void dismiss_action_sheet(AppCtx *ctx);
static void open_action_sheet_for_item(AppCtx *ctx, const char *kind, const char *val_id, const char *chars, const char *hover);
static void open_action_sheet_add_snippet(AppCtx *ctx);
static void rebuild_chip_bar(AppCtx *ctx, const char *page);
static void save_window_geometry(AppCtx *ctx);

static const double TONE_RGB[6][3] = {
    { 255.0 / 255.0, 200.0 / 255.0,  61.0 / 255.0 },
    { 247.0 / 255.0, 215.0 / 255.0, 196.0 / 255.0 },
    { 216.0 / 255.0, 176.0 / 255.0, 148.0 / 255.0 },
    { 187.0 / 255.0, 145.0 / 255.0, 103.0 / 255.0 },
    { 142.0 / 255.0,  86.0 / 255.0,  46.0 / 255.0 },
    {  97.0 / 255.0,  61.0 / 255.0,  48.0 / 255.0 },
};

static void draw_title_gear(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    double m = (w < h ? w : h);
    double r_in = m * 0.19, r_mid = m * 0.34, r_tooth = m * 0.45;
    cairo_set_line_width(cr, 1.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_arc(cr, cx, cy, r_in, 0, 2.0 * M_PI);
    cairo_stroke(cr);
    cairo_arc(cr, cx, cy, r_mid, 0, 2.0 * M_PI);
    cairo_stroke(cr);
    for (int i = 0; i < 8; i++) {
        double ang = i * (M_PI / 4.0);
        cairo_move_to(cr, cx + cos(ang) * r_mid, cy + sin(ang) * r_mid);
        cairo_line_to(cr, cx + cos(ang) * r_tooth, cy + sin(ang) * r_tooth);
    }
    cairo_stroke(cr);
}

static void draw_title_close(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    double r = (w < h ? w : h) * 0.30;
    cairo_set_line_width(cr, 1.25);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, cx - r, cy - r); cairo_line_to(cr, cx + r, cy + r);
    cairo_move_to(cr, cx + r, cy - r); cairo_line_to(cr, cx - r, cy + r);
    cairo_stroke(cr);
}

static void draw_chevron(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    int dir = GPOINTER_TO_INT(data); /* -1 = left, +1 = right */
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.4);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    if (dir < 0) {
        cairo_move_to(cr, cx + 2.0, cy - 4.0);
        cairo_line_to(cr, cx - 2.0, cy);
        cairo_line_to(cr, cx + 2.0, cy + 4.0);
    } else {
        cairo_move_to(cr, cx - 2.0, cy - 4.0);
        cairo_line_to(cr, cx + 2.0, cy);
        cairo_line_to(cr, cx - 2.0, cy + 4.0);
    }
    cairo_stroke(cr);
}

static GtkWidget *make_vector_btn(const char *css_class, int btn_sz, int icon_sz, GtkDrawingAreaDrawFunc fn, gpointer fn_data) {
    GtkWidget *b = gtk_button_new();
    gtk_widget_add_css_class(b, css_class);
    gtk_widget_set_size_request(b, btn_sz, btn_sz);
    gtk_widget_set_halign(b, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    gtk_widget_set_can_focus(b, FALSE);
    GtkWidget *area = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(area), icon_sz);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(area), icon_sz);
    gtk_widget_set_halign(area, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(area, GTK_ALIGN_CENTER);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area), fn, fn_data, NULL);
    gtk_button_set_child(GTK_BUTTON(b), area);
    return b;
}

/* Uniform 16x16 monochrome Cairo vector icons for the 6 emoji categories */
static void draw_cat_icon(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    int idx = GPOINTER_TO_INT(data);
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    cairo_set_line_width(cr, 1.35);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    double cx = w / 2.0, cy = h / 2.0;

    if (idx == 0) {
        /* Smileys */
        cairo_arc(cr, cx, cy, 6.2, 0, 2.0 * M_PI);
        cairo_stroke(cr);
        cairo_arc(cr, cx - 2.1, cy - 1.4, 0.85, 0, 2.0 * M_PI); cairo_fill(cr);
        cairo_arc(cr, cx + 2.1, cy - 1.4, 0.85, 0, 2.0 * M_PI); cairo_fill(cr);
        cairo_arc(cr, cx, cy + 0.3, 3.2, 0.22 * M_PI, 0.78 * M_PI);
        cairo_stroke(cr);
    } else if (idx == 1) {
        /* People */
        cairo_arc(cr, cx, cy - 2.6, 2.5, 0, 2.0 * M_PI);
        cairo_stroke(cr);
        cairo_arc(cr, cx, cy + 6.4, 5.2, 1.15 * M_PI, 1.85 * M_PI);
        cairo_stroke(cr);
    } else if (idx == 2) {
        /* Celebrations & objects (star/spark) */
        for (int i = 0; i < 10; i++) {
            double r = (i % 2 == 0) ? 6.2 : 2.7;
            double a = -M_PI / 2.0 + i * (M_PI / 5.0);
            double px = cx + cos(a) * r, py = cy + sin(a) * r;
            if (i == 0) cairo_move_to(cr, px, py);
            else cairo_line_to(cr, px, py);
        }
        cairo_close_path(cr);
        cairo_stroke(cr);
    } else if (idx == 3) {
        /* Food & plants (cup) */
        cairo_move_to(cr, cx - 4.5, cy - 2.5);
        cairo_line_to(cr, cx - 4.5, cy + 2.5);
        cairo_arc(cr, cx - 1.0, cy + 2.5, 3.5, M_PI, 0.0);
        cairo_line_to(cr, cx + 2.5, cy - 2.5);
        cairo_close_path(cr);
        cairo_stroke(cr);
        cairo_arc(cr, cx + 2.8, cy + 0.2, 2.2, -M_PI / 2.0, M_PI / 2.0);
        cairo_stroke(cr);
        cairo_move_to(cr, cx - 5.2, cy + 6.0);
        cairo_line_to(cr, cx + 3.8, cy + 6.0);
        cairo_stroke(cr);
    } else if (idx == 4) {
        /* Travel & places (globe) */
        cairo_arc(cr, cx, cy, 6.0, 0, 2.0 * M_PI);
        cairo_stroke(cr);
        cairo_move_to(cr, cx - 6.0, cy); cairo_line_to(cr, cx + 6.0, cy);
        cairo_stroke(cr);
        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_scale(cr, 0.48, 1.0);
        cairo_arc(cr, 0, 0, 6.0, 0, 2.0 * M_PI);
        cairo_restore(cr);
        cairo_stroke(cr);
    } else {
        /* Symbols (heart) */
        cairo_move_to(cr, cx, cy + 5.2);
        cairo_curve_to(cr, cx - 6.8, cy + 1.2, cx - 6.8, cy - 5.0, cx - 3.0, cy - 5.0);
        cairo_curve_to(cr, cx - 1.1, cy - 5.0, cx, cy - 3.4, cx, cy - 2.2);
        cairo_curve_to(cr, cx, cy - 3.4, cx + 1.1, cy - 5.0, cx + 3.0, cy - 5.0);
        cairo_curve_to(cr, cx + 6.8, cy - 5.0, cx + 6.8, cy + 1.2, cx, cy + 5.2);
        cairo_stroke(cr);
    }
}

static void draw_tone_swatch(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(area), "tone_idx"));
    double cx = w / 2.0, cy = h / 2.0;
    cairo_arc(cr, cx, cy, 7.4, 0, 2.0 * M_PI);
    cairo_set_source_rgb(cr, TONE_RGB[idx][0], TONE_RGB[idx][1], TONE_RGB[idx][2]);
    cairo_fill(cr);
    if (ctx->tone_index == idx) {
        cairo_arc(cr, cx, cy, 9.2, 0, 2.0 * M_PI);
        cairo_set_source_rgb(cr, 0.0, 103.0 / 255.0, 192.0 / 255.0);
        cairo_set_line_width(cr, 2.0);
        cairo_stroke(cr);
    }
}

static void redraw_tone_swatches(AppCtx *ctx) {
    for (int i = 0; i < 6; i++) {
        if (ctx->tone_areas[i]) gtk_widget_queue_draw(ctx->tone_areas[i]);
        if (ctx->settings_tone_areas[i]) gtk_widget_queue_draw(ctx->settings_tone_areas[i]);
    }
}

static void b_set(const char *k, const char *v) {
    emocon_blood_set_setting((const uint8_t *)k, strlen(k), (const uint8_t *)v, strlen(v));
}

static void load_config_kv(AppCtx *ctx) {
    uint8_t buf[2048];
    uint64_t n = emocon_blood_get_config_kv(buf, sizeof(buf) - 1);
    buf[n] = '\0';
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

    char *saveptr = NULL;
    for (char *line = strtok_r((char *)buf, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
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
    ctx->has_saved_pos = (got_x && got_y);
    ctx->last_saved_w = ctx->panel_w;
    ctx->last_saved_h = ctx->panel_h;
}

static void apply_theme(AppCtx *ctx) {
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

/* Interactive expanding Cairo overlay scrollbar (GTK4 native overlay scrollbar is hidden
 * via CSS to prevent pixman_region32_init_rect negative-width warnings).
 * Thin 3px pill at rest; expands to 6.5px on hover/drag with click-to-jump and 1:1 drag. */
typedef struct {
    AppCtx *ctx;
    GtkWidget *sw;
    GtkWidget *area;
    bool hovered;
    bool dragging;
    double drag_start_val;
} ScrollOverlay;

static void draw_rounded_pill(cairo_t *cr, double x, double y, double w, double h) {
    double r = fmin(w * 0.5, h * 0.5);
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2.0, 0.0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0.0, M_PI / 2.0);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2.0, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
    cairo_close_path(cr);
    cairo_fill(cr);
}

static void draw_thin_scrollbar(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)area;
    ScrollOverlay *so = (ScrollOverlay *)data;
    if (!so || !so->sw || h <= 4) return;
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(so->sw));
    if (!adj) return;
    double upper = gtk_adjustment_get_upper(adj);
    double page = gtk_adjustment_get_page_size(adj);
    double val = gtk_adjustment_get_value(adj);
    if (upper <= page + 1.0) return;

    bool active = (so->hovered || so->dragging);
    double bar_w = active ? 6.5 : 3.0;
    double x0 = (double)w - bar_w - 2.0;

    if (active) {
        if (so->ctx->is_dark) cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.06);
        else cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.06);
        draw_rounded_pill(cr, x0, 0.0, bar_w, (double)h);
    }

    double thumb_h = fmax(28.0, (page / upper) * (double)h);
    if (thumb_h > (double)h) thumb_h = (double)h;
    double frac = val / (upper - page);
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;
    double thumb_y = frac * ((double)h - thumb_h);

    if (so->dragging) {
        if (so->ctx->is_dark) cairo_set_source_rgba(cr, 0.30, 0.76, 1.0, 0.88);
        else cairo_set_source_rgba(cr, 0.0, 0.47, 0.83, 0.88);
    } else if (so->hovered) {
        if (so->ctx->is_dark) cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.50);
        else cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.45);
    } else {
        if (so->ctx->is_dark) cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.24);
        else cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.24);
    }
    draw_rounded_pill(cr, x0, thumb_y, bar_w, thumb_h);
}

static void on_sb_enter(GtkEventControllerMotion *m, double x, double y, gpointer data) {
    (void)m; (void)x; (void)y;
    ScrollOverlay *so = (ScrollOverlay *)data;
    so->hovered = true;
    gtk_widget_queue_draw(so->area);
}

static void on_sb_leave(GtkEventControllerMotion *m, gpointer data) {
    (void)m;
    ScrollOverlay *so = (ScrollOverlay *)data;
    so->hovered = false;
    gtk_widget_queue_draw(so->area);
}

static void on_sb_drag_begin(GtkGestureDrag *g, double start_x, double start_y, gpointer data) {
    (void)g; (void)start_x;
    ScrollOverlay *so = (ScrollOverlay *)data;
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(so->sw));
    if (!adj) return;
    double upper = gtk_adjustment_get_upper(adj);
    double page = gtk_adjustment_get_page_size(adj);
    int h = gtk_widget_get_height(so->area);
    if (upper <= page + 1.0 || h <= 4) return;

    double thumb_h = fmax(28.0, (page / upper) * (double)h);
    double val = gtk_adjustment_get_value(adj);
    double frac = val / (upper - page);
    double thumb_y = frac * ((double)h - thumb_h);

    /* Click outside thumb jumps directly to that scroll position */
    if (start_y < thumb_y || start_y > thumb_y + thumb_h) {
        double target_frac = (start_y - thumb_h * 0.5) / fmax(1.0, (double)h - thumb_h);
        if (target_frac < 0.0) target_frac = 0.0;
        if (target_frac > 1.0) target_frac = 1.0;
        gtk_adjustment_set_value(adj, target_frac * (upper - page));
    }
    so->dragging = true;
    so->drag_start_val = gtk_adjustment_get_value(adj);
    gtk_widget_queue_draw(so->area);
}

static void on_sb_drag_update(GtkGestureDrag *g, double ox, double oy, gpointer data) {
    (void)g; (void)ox;
    ScrollOverlay *so = (ScrollOverlay *)data;
    if (!so->dragging) return;
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(so->sw));
    if (!adj) return;
    double upper = gtk_adjustment_get_upper(adj);
    double page = gtk_adjustment_get_page_size(adj);
    int h = gtk_widget_get_height(so->area);
    if (upper <= page + 1.0 || h <= 4) return;

    double thumb_h = fmax(28.0, (page / upper) * (double)h);
    double track = fmax(1.0, (double)h - thumb_h);
    double next = so->drag_start_val + (oy / track) * (upper - page);
    if (next < 0.0) next = 0.0;
    if (next > upper - page) next = upper - page;
    gtk_adjustment_set_value(adj, next);
}

static void on_sb_drag_end(GtkGestureDrag *g, double ox, double oy, gpointer data) {
    (void)g; (void)ox; (void)oy;
    ScrollOverlay *so = (ScrollOverlay *)data;
    so->dragging = false;
    gtk_widget_queue_draw(so->area);
}

static void on_vadj_redraw(GtkAdjustment *adj, gpointer data) {
    (void)adj;
    gtk_widget_queue_draw(GTK_WIDGET(data));
}

static GtkWidget *wrap_with_thin_scrollbar(AppCtx *ctx, GtkWidget *sw) {
    GtkWidget *ov = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(ov), sw);
    GtkWidget *bar = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(bar), 12);
    gtk_widget_set_halign(bar, GTK_ALIGN_END);
    gtk_widget_set_valign(bar, GTK_ALIGN_FILL);
    gtk_widget_set_margin_end(bar, 1);
    gtk_widget_set_margin_top(bar, 4);
    gtk_widget_set_margin_bottom(bar, 4);
    gtk_widget_set_can_target(bar, TRUE);
    gtk_widget_set_can_focus(bar, FALSE);

    ScrollOverlay *so = g_new0(ScrollOverlay, 1);
    so->ctx = ctx;
    so->sw = sw;
    so->area = bar;
    g_object_set_data_full(G_OBJECT(bar), "sb_state", so, g_free);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bar), draw_thin_scrollbar, so, NULL);

    GtkEventController *mot = gtk_event_controller_motion_new();
    g_signal_connect(mot, "enter", G_CALLBACK(on_sb_enter), so);
    g_signal_connect(mot, "leave", G_CALLBACK(on_sb_leave), so);
    gtk_widget_add_controller(bar, mot);

    GtkGesture *drag = gtk_gesture_drag_new();
    g_signal_connect(drag, "drag-begin", G_CALLBACK(on_sb_drag_begin), so);
    g_signal_connect(drag, "drag-update", G_CALLBACK(on_sb_drag_update), so);
    g_signal_connect(drag, "drag-end", G_CALLBACK(on_sb_drag_end), so);
    gtk_widget_add_controller(bar, GTK_EVENT_CONTROLLER(drag));

    GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sw));
    if (vadj) {
        g_signal_connect(vadj, "value-changed", G_CALLBACK(on_vadj_redraw), bar);
        g_signal_connect(vadj, "changed", G_CALLBACK(on_vadj_redraw), bar);
    }
    gtk_overlay_add_overlay(GTK_OVERLAY(ov), bar);
    return ov;
}

static unsigned long get_window_xid(AppCtx *ctx) {
    GdkSurface *surf = gtk_native_get_surface(GTK_NATIVE(ctx->win));
    if (surf && GDK_IS_X11_SURFACE(surf)) {
        return (unsigned long)gdk_x11_surface_get_xid(surf);
    }
    return ctx->xid;
}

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
        g_application_quit(G_APPLICATION(ctx->app));
        return G_SOURCE_REMOVE;
    }
    g_timeout_add(85, remap_after_search_cb, ctx);
    return G_SOURCE_REMOVE;
}

static void deliver_text(AppCtx *ctx, const char *chars) {
    if (!chars || !*chars || getenv("EMOCON_SELFTEST")) return;
    if (ctx->search_active || gtk_window_is_active(GTK_WINDOW(ctx->win))) {
        ctx->search_active = false;
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
        if (emocon_bridge_focus_last()) {
            emocon_ibus_commit(chars);
            if (ctx->close_on_pick) g_application_quit(G_APPLICATION(ctx->app));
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
    if (ctx->close_on_pick) g_application_quit(G_APPLICATION(ctx->app));
}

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
    g_free(d->kind);
    g_free(d->val_id);
    g_free(d->chars);
    g_free(d->hover);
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
    emocon_blood_record_recent(
        (const uint8_t *)d->kind, strlen(d->kind),
        (const uint8_t *)d->val_id, strlen(d->val_id));
    deliver_text(d->ctx, d->chars);
    if (strcmp(d->ctx->page, "emoji") == 0 && d->ctx->query[0] == '\0'
        && strcmp(d->ctx->active_cat, EMOJI_CATS[0]) == 0) {
        rebuild_recents_in_place(d->ctx);
    }
}

static void on_cell_right_click(GtkGestureClick *g, int n_press, double x, double y, gpointer user_data) {
    (void)g; (void)n_press; (void)x; (void)y;
    CellData *d = (CellData *)user_data;
    open_action_sheet_for_item(d->ctx, d->kind, d->val_id, d->chars, d->hover);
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

static void clear_box(GtkWidget *box) {
    GtkWidget *c = gtk_widget_get_first_child(box);
    while (c) {
        GtkWidget *next = gtk_widget_get_next_sibling(c);
        gtk_box_remove(GTK_BOX(box), c);
        c = next;
    }
}

typedef struct {
    GtkAdjustment *adj;
    double val;
} ScrollRestore;

static gboolean restore_scroll_idle(gpointer data) {
    ScrollRestore *sr = (ScrollRestore *)data;
    double max_v = gtk_adjustment_get_upper(sr->adj) - gtk_adjustment_get_page_size(sr->adj);
    if (max_v < 0.0) max_v = 0.0;
    gtk_adjustment_set_value(sr->adj, sr->val > max_v ? max_v : sr->val);
    g_free(sr);
    return G_SOURCE_REMOVE;
}

typedef struct {
    AppCtx *ctx;
    double old_val;
    int old_recents_h;
} RecentsScrollFix;

static gboolean fix_recents_scroll_cb(gpointer data) {
    RecentsScrollFix *fix = (RecentsScrollFix *)data;
    gtk_widget_set_size_request(fix->ctx->recents_box, -1, -1);
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(fix->ctx->scroll));
    if (adj && fix->old_val > 0.0) {
        int new_h = gtk_widget_get_height(fix->ctx->recents_box);
        int delta = (fix->old_recents_h > 0 && new_h > 0) ? (new_h - fix->old_recents_h) : 0;
        double target = fix->old_val + (double)delta;
        double max_v = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
        if (max_v < 0.0) max_v = 0.0;
        if (target < 0.0) target = 0.0;
        if (target > max_v) target = max_v;
        gtk_adjustment_set_value(adj, target);
    }
    g_free(fix);
    return G_SOURCE_REMOVE;
}

static void on_toggle_recents_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    ctx->recents_expanded = !ctx->recents_expanded;
    b_set("recents_expanded", ctx->recents_expanded ? "1" : "0");
    rebuild_recents_in_place(ctx);
}

static void on_add_snippet_pill(GtkButton *btn, gpointer data) {
    (void)btn;
    open_action_sheet_add_snippet((AppCtx *)data);
}

static void activate_window_for_typing(AppCtx *ctx, guint32 ev_time) {
    ctx->search_active = true;
    unsigned long xid = get_window_xid(ctx);
    if (xid) {
        ctx->xid = xid;
        emocon_x11_set_accept_input(xid, true);
        emocon_x11_activate_window(xid, ev_time);
    }
}

static void on_entry_click_focus(GtkGestureClick *g, int n_press, double x, double y, gpointer data) {
    (void)n_press; (void)x; (void)y;
    AppCtx *ctx = (AppCtx *)data;
    activate_window_for_typing(ctx, gtk_event_controller_get_current_event_time(GTK_EVENT_CONTROLLER(g)));
    GtkWidget *w = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(g));
    if (w) gtk_widget_grab_focus(w);
}

static void dismiss_action_sheet(AppCtx *ctx) {
    if (!ctx->sheet_revealer) return;
    gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), FALSE);
    clear_box(ctx->sheet_card);
    ctx->sheet_tags_entry = NULL;
    ctx->sheet_add_text_entry = NULL;
    ctx->sheet_add_tags_entry = NULL;
    if (ctx->search_active && ctx->query[0] == '\0') {
        ctx->search_active = false;
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
    }
}

static void on_sheet_close_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    dismiss_action_sheet((AppCtx *)data);
}

static void on_sheet_pin_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    int pinned = emocon_blood_toggle_pin(
        (const uint8_t *)ctx->sheet_kind, strlen(ctx->sheet_kind),
        (const uint8_t *)ctx->sheet_val_id, strlen(ctx->sheet_val_id));
    gtk_button_set_label(btn, pinned ? "★ Unpin" : "★ Pin");
    if (pinned) gtk_widget_add_css_class(GTK_WIDGET(btn), "pinned");
    else gtk_widget_remove_css_class(GTK_WIDGET(btn), "pinned");
    char msg[160];
    snprintf(msg, sizeof(msg), "%s  %s", ctx->sheet_chars, pinned ? "Pinned ★" : "Unpinned");
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
    if (strcmp(ctx->page, "emoji") == 0 && ctx->query[0] == '\0'
        && strcmp(ctx->active_cat, EMOJI_CATS[0]) == 0) {
        rebuild_recents_in_place(ctx);
    }
}

static void on_sheet_delete_snippet(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_blood_remove_snippet((const uint8_t *)ctx->sheet_val_id, strlen(ctx->sheet_val_id));
    dismiss_action_sheet(ctx);
    rebuild_chip_bar(ctx, ctx->page);
    rebuild_view(ctx, true);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Custom snippet deleted");
}

typedef struct {
    AppCtx *ctx;
    char *hex;
    char *chars;
} TonePickData;

static void tone_pick_free(gpointer p, GClosure *c) {
    (void)c;
    TonePickData *d = (TonePickData *)p;
    g_free(d->hex);
    g_free(d->chars);
    g_free(d);
}

static void on_sheet_tone_pick(GtkButton *btn, gpointer data) {
    (void)btn;
    TonePickData *d = (TonePickData *)data;
    AppCtx *ctx = d->ctx;
    emocon_blood_record_recent((const uint8_t *)"emoji", 5, (const uint8_t *)d->hex, strlen(d->hex));
    char *txt = g_strdup(d->chars);
    dismiss_action_sheet(ctx);
    deliver_text(ctx, txt);
    g_free(txt);
    if (strcmp(ctx->page, "emoji") == 0 && ctx->query[0] == '\0'
        && strcmp(ctx->active_cat, EMOJI_CATS[0]) == 0) {
        rebuild_recents_in_place(ctx);
    }
}

static void on_sheet_save_tags(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->sheet_tags_entry) return;
    const char *tags = gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_tags_entry));
    emocon_blood_set_custom_tags(
        (const uint8_t *)ctx->sheet_val_id, strlen(ctx->sheet_val_id),
        (const uint8_t *)(tags ? tags : ""), tags ? strlen(tags) : 0);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Custom search tags saved ✓");
    dismiss_action_sheet(ctx);
}

static void on_sheet_add_snippet_submit(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->sheet_add_text_entry) return;
    const char *txt = gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_text_entry));
    if (!txt || !*txt) return;
    const char *tags = ctx->sheet_add_tags_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_tags_entry)) : "";
    emocon_blood_add_snippet(
        (const uint8_t *)txt, strlen(txt),
        (const uint8_t *)(tags ? tags : ""), tags ? strlen(tags) : 0);
    dismiss_action_sheet(ctx);
    rebuild_chip_bar(ctx, ctx->page);
    rebuild_view(ctx, false);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Custom snippet added ✓");
}

static void open_action_sheet_for_item(AppCtx *ctx, const char *kind, const char *val_id, const char *chars, const char *hover) {
    snprintf(ctx->sheet_kind, sizeof(ctx->sheet_kind), "%s", kind);
    snprintf(ctx->sheet_val_id, sizeof(ctx->sheet_val_id), "%s", val_id);
    snprintf(ctx->sheet_chars, sizeof(ctx->sheet_chars), "%s", chars);
    snprintf(ctx->sheet_hover, sizeof(ctx->sheet_hover), "%s", hover);

    uint8_t info_buf[2048];
    uint64_t n = emocon_blood_get_item_info(
        (const uint8_t *)ctx->data_dir, strlen(ctx->data_dir),
        (const uint8_t *)kind, strlen(kind),
        (const uint8_t *)val_id, strlen(val_id),
        info_buf, sizeof(info_buf) - 1);
    info_buf[n] = '\0';

    bool pinned = false, is_custom = false;
    char tags_csv[512] = "";
    char var_hex[8][64];
    char var_chars[8][64];
    int n_vars = 0;

    char *sp = NULL;
    for (char *line = strtok_r((char *)info_buf, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
        if (strncmp(line, "PIN\t", 4) == 0) pinned = (line[4] == '1');
        else if (strncmp(line, "CUSTOM\t", 7) == 0) is_custom = (line[7] == '1');
        else if (strncmp(line, "TAGS\t", 5) == 0) snprintf(tags_csv, sizeof(tags_csv), "%s", line + 5);
        else if (strncmp(line, "V\t", 2) == 0 && n_vars < 8) {
            char *p1 = line + 2;
            char *t2 = strchr(p1, '\t');
            if (t2) {
                *t2 = '\0';
                snprintf(var_hex[n_vars], sizeof(var_hex[n_vars]), "%s", p1);
                snprintf(var_chars[n_vars], sizeof(var_chars[n_vars]), "%s", t2 + 1);
                n_vars++;
            }
        }
    }

    clear_box(ctx->sheet_card);
    ctx->sheet_tags_entry = NULL;
    ctx->sheet_add_text_entry = NULL;
    ctx->sheet_add_tags_entry = NULL;

    /* Header row */
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    char tbuf[320];
    snprintf(tbuf, sizeof(tbuf), "%s  %s", chars, hover);
    GtkWidget *tlbl = gtk_label_new(tbuf);
    gtk_widget_add_css_class(tlbl, "emocon-sheet-title");
    gtk_label_set_xalign(GTK_LABEL(tlbl), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(tlbl), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(tlbl, TRUE);
    gtk_box_append(GTK_BOX(hdr), tlbl);

    GtkWidget *pin_btn = gtk_button_new_with_label(pinned ? "★ Unpin" : "★ Pin");
    gtk_widget_add_css_class(pin_btn, "emocon-action-pill");
    if (pinned) gtk_widget_add_css_class(pin_btn, "pinned");
    gtk_widget_set_can_focus(pin_btn, FALSE);
    g_signal_connect(pin_btn, "clicked", G_CALLBACK(on_sheet_pin_clicked), ctx);
    gtk_box_append(GTK_BOX(hdr), pin_btn);

    if (is_custom) {
        GtkWidget *del_btn = gtk_button_new_with_label("Delete");
        gtk_widget_add_css_class(del_btn, "emocon-danger-pill");
        gtk_widget_set_can_focus(del_btn, FALSE);
        g_signal_connect(del_btn, "clicked", G_CALLBACK(on_sheet_delete_snippet), ctx);
        gtk_box_append(GTK_BOX(hdr), del_btn);
    }

    GtkWidget *xbtn = make_vector_btn("emocon-sheet-close", 24, 14, draw_title_close, NULL);
    g_signal_connect(xbtn, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
    gtk_box_append(GTK_BOX(hdr), xbtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), hdr);

    /* One-off skin tone row (emoji only) */
    if (n_vars > 1) {
        GtkWidget *trow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        gtk_box_set_homogeneous(GTK_BOX(trow), TRUE);
        for (int i = 0; i < n_vars; i++) {
            GtkWidget *tb = gtk_button_new_with_label(var_chars[i]);
            gtk_widget_add_css_class(tb, "emocon-cell");
            gtk_widget_add_css_class(tb, "emocon-sheet-tonecell");
            gtk_widget_set_size_request(tb, 40, 40);
            gtk_widget_set_can_focus(tb, FALSE);
            TonePickData *td = g_new0(TonePickData, 1);
            td->ctx = ctx;
            td->hex = g_strdup(var_hex[i]);
            td->chars = g_strdup(var_chars[i]);
            g_signal_connect_data(tb, "clicked", G_CALLBACK(on_sheet_tone_pick), td, tone_pick_free, 0);
            gtk_box_append(GTK_BOX(trow), tb);
        }
        gtk_box_append(GTK_BOX(ctx->sheet_card), trow);
    }

    /* Custom search tags row (emoji only) */
    if (strcmp(kind, "emoji") == 0) {
        GtkWidget *tag_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *te = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(te), "Custom search tags (comma-separated)");
        gtk_editable_set_text(GTK_EDITABLE(te), tags_csv);
        gtk_widget_add_css_class(te, "emocon-search");
        gtk_widget_add_css_class(te, "emocon-tags-entry");
        gtk_widget_set_hexpand(te, TRUE);
        gtk_widget_set_size_request(te, -1, 30);
        GtkGesture *tc = gtk_gesture_click_new();
        gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(tc), GTK_PHASE_CAPTURE);
        g_signal_connect(tc, "pressed", G_CALLBACK(on_entry_click_focus), ctx);
        gtk_widget_add_controller(te, GTK_EVENT_CONTROLLER(tc));
        g_signal_connect(te, "activate", G_CALLBACK(on_sheet_save_tags), ctx);
        ctx->sheet_tags_entry = te;
        gtk_box_append(GTK_BOX(tag_row), te);

        GtkWidget *sbtn = gtk_button_new_with_label("Save");
        gtk_widget_add_css_class(sbtn, "emocon-action-pill");
        gtk_widget_set_can_focus(sbtn, FALSE);
        g_signal_connect(sbtn, "clicked", G_CALLBACK(on_sheet_save_tags), ctx);
        gtk_box_append(GTK_BOX(tag_row), sbtn);
        gtk_box_append(GTK_BOX(ctx->sheet_card), tag_row);
    }

    gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), TRUE);
}

static void open_action_sheet_add_snippet(AppCtx *ctx) {
    clear_box(ctx->sheet_card);
    ctx->sheet_tags_entry = NULL;

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *tlbl = gtk_label_new("Add custom kaomoji / snippet");
    gtk_widget_add_css_class(tlbl, "emocon-sheet-title");
    gtk_label_set_xalign(GTK_LABEL(tlbl), 0.0f);
    gtk_widget_set_hexpand(tlbl, TRUE);
    gtk_box_append(GTK_BOX(hdr), tlbl);

    GtkWidget *xbtn = make_vector_btn("emocon-sheet-close", 24, 14, draw_title_close, NULL);
    g_signal_connect(xbtn, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
    gtk_box_append(GTK_BOX(hdr), xbtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), hdr);

    GtkWidget *e1 = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(e1), "Kaomoji or snippet text (e.g. (╯°□°)╯)");
    gtk_widget_add_css_class(e1, "emocon-search");
    gtk_widget_add_css_class(e1, "emocon-tags-entry");
    gtk_widget_set_size_request(e1, -1, 30);
    GtkGesture *c1 = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(c1), GTK_PHASE_CAPTURE);
    g_signal_connect(c1, "pressed", G_CALLBACK(on_entry_click_focus), ctx);
    gtk_widget_add_controller(e1, GTK_EVENT_CONTROLLER(c1));
    ctx->sheet_add_text_entry = e1;
    gtk_box_append(GTK_BOX(ctx->sheet_card), e1);

    GtkWidget *row2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *e2 = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(e2), "Tags (optional, comma-separated)");
    gtk_widget_add_css_class(e2, "emocon-search");
    gtk_widget_add_css_class(e2, "emocon-tags-entry");
    gtk_widget_set_hexpand(e2, TRUE);
    gtk_widget_set_size_request(e2, -1, 30);
    GtkGesture *c2 = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(c2), GTK_PHASE_CAPTURE);
    g_signal_connect(c2, "pressed", G_CALLBACK(on_entry_click_focus), ctx);
    gtk_widget_add_controller(e2, GTK_EVENT_CONTROLLER(c2));
    g_signal_connect(e2, "activate", G_CALLBACK(on_sheet_add_snippet_submit), ctx);
    ctx->sheet_add_tags_entry = e2;
    gtk_box_append(GTK_BOX(row2), e2);

    GtkWidget *abtn = gtk_button_new_with_label("Add");
    gtk_widget_add_css_class(abtn, "emocon-action-pill");
    gtk_widget_set_can_focus(abtn, FALSE);
    g_signal_connect(abtn, "clicked", G_CALLBACK(on_sheet_add_snippet_submit), ctx);
    gtk_box_append(GTK_BOX(row2), abtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), row2);

    gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), TRUE);
    activate_window_for_typing(ctx, 0);
    gtk_widget_grab_focus(e1);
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
            if (t3) {
                *t3 = '\0';
                total_count = atoi(t3 + 1);
            }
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
            gtk_widget_set_margin_start(cur_grid, 14);
            gtk_widget_set_margin_end(cur_grid, 14);
            gtk_widget_set_margin_top(cur_grid, 2);
            if (strcmp(skind, "kaomoji") == 0) {
                cols = ctx->kao_cols;
                gtk_grid_set_row_homogeneous(GTK_GRID(cur_grid), TRUE);
                gtk_grid_set_column_spacing(GTK_GRID(cur_grid), 6);
                gtk_grid_set_row_spacing(GTK_GRID(cur_grid), 6);
            } else if (is_rec_sec || strcmp(skind, "mixed") == 0) {
                cols = ctx->emoji_cols;
                gtk_grid_set_row_homogeneous(GTK_GRID(cur_grid), TRUE);
                gtk_grid_set_column_spacing(GTK_GRID(cur_grid), 6);
                gtk_grid_set_row_spacing(GTK_GRID(cur_grid), 6);
                gtk_widget_add_css_class(cur_grid, "emocon-recent-grid");
            } else if (strcmp(skind, "symbol") == 0) {
                cols = ctx->sym_cols;
                gtk_grid_set_row_homogeneous(GTK_GRID(cur_grid), TRUE);
                gtk_grid_set_column_spacing(GTK_GRID(cur_grid), 6);
                gtk_grid_set_row_spacing(GTK_GRID(cur_grid), 6);
            } else {
                cols = ctx->emoji_cols;
                gtk_grid_set_row_homogeneous(GTK_GRID(cur_grid), TRUE);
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

static void rebuild_recents_in_place(AppCtx *ctx) {
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
    double old_v = adj ? gtk_adjustment_get_value(adj) : 0.0;
    int old_h = gtk_widget_get_height(ctx->recents_box);

    /* Hold height across child swap so recents_box never collapses to 0 and flashes scroll */
    if (old_h > 0) {
        gtk_widget_set_size_request(ctx->recents_box, -1, old_h);
    }
    clear_box(ctx->recents_box);
    uint64_t n = emocon_blood_get_recents_view(
        (const uint8_t *)ctx->data_dir, strlen(ctx->data_dir),
        ctx->view_buf, VIEW_BUF_CAP - 1);
    ctx->view_buf[n] = '\0';
    populate_sections_from_buf(ctx, (char *)ctx->view_buf, ctx->recents_box, NULL);

    RecentsScrollFix *fix = g_new0(RecentsScrollFix, 1);
    fix->ctx = ctx;
    fix->old_val = old_v;
    fix->old_recents_h = old_h;
    g_idle_add(fix_recents_scroll_cb, fix);
}

static void rebuild_view(AppCtx *ctx, bool preserve_scroll) {
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
    double saved_v = (preserve_scroll && adj) ? gtk_adjustment_get_value(adj) : 0.0;

    clear_box(ctx->recents_box);
    clear_box(ctx->main_box);
    if (ctx->section_widgets) g_hash_table_remove_all(ctx->section_widgets);
    uint64_t n = emocon_blood_get_view(
        (const uint8_t *)ctx->data_dir, strlen(ctx->data_dir),
        (const uint8_t *)ctx->page, strlen(ctx->page),
        (const uint8_t *)ctx->active_cat, strlen(ctx->active_cat),
        (const uint8_t *)ctx->query, strlen(ctx->query),
        ctx->view_buf, VIEW_BUF_CAP - 1);
    ctx->view_buf[n] = '\0';

    populate_sections_from_buf(ctx, (char *)ctx->view_buf, ctx->recents_box, ctx->main_box);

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

static void on_chip_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *cname = (const char *)g_object_get_data(G_OBJECT(btn), "chip_name");
    if (!cname) return;
    /* Update active chip indicator */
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
            double target = (double)pt.y - 4.0;
            if (target < 0.0) target = 0.0;
            double max_v = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
            if (max_v < 0.0) max_v = 0.0;
            if (target > max_v) target = max_v;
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
    double next = gtk_adjustment_get_value(hadj) + delta * 60.0;
    if (next < 0.0) next = 0.0;
    if (next > max_v) next = max_v;
    gtk_adjustment_set_value(hadj, next);
    return TRUE;
}

static void rebuild_chip_bar(AppCtx *ctx, const char *page) {
    if (!ctx->chip_box) return;
    clear_box(ctx->chip_box);
    if (strcmp(page, "kaomoji") != 0 && strcmp(page, "symbols") != 0) return;

    uint8_t buf[2048];
    uint64_t n = emocon_blood_get_chips(
        (const uint8_t *)ctx->data_dir, strlen(ctx->data_dir),
        (const uint8_t *)page, strlen(page),
        buf, sizeof(buf) - 1);
    buf[n] = '\0';

    int idx = 0;
    char *sp = NULL;
    for (char *line = strtok_r((char *)buf, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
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

static void update_tab_indicators(AppCtx *ctx) {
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

static void update_cat_indicators(AppCtx *ctx) {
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
    dismiss_action_sheet(ctx);
    gtk_widget_remove_css_class(ctx->settings_btn, "active");
    gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), "main");
    bool is_emoji = (strcmp(name, "emoji") == 0);
    gtk_widget_set_visible(ctx->cat_bar, is_emoji);
    gtk_widget_set_visible(ctx->chip_bar, !is_emoji);
    gtk_widget_set_visible(ctx->search_entry, TRUE);
    update_tab_indicators(ctx);
    if (!is_emoji) rebuild_chip_bar(ctx, name);
    rebuild_view(ctx, false);
}

static void on_cat_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *cat = (const char *)g_object_get_data(G_OBJECT(btn), "cat");
    snprintf(ctx->active_cat, sizeof(ctx->active_cat), "%s", cat);
    update_cat_indicators(ctx);
    rebuild_view(ctx, false);
}

static void on_tone_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "tone"));
    ctx->tone_index = idx;
    char s[16]; snprintf(s, sizeof(s), "%d", idx);
    b_set("tone_index", s);
    redraw_tone_swatches(ctx);
    rebuild_view(ctx, true);
}

static GtkWidget *make_tone_strip(AppCtx *ctx, GtkWidget **out_areas) {
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_set_halign(bar, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(bar, 6);
    gtk_widget_set_margin_bottom(bar, 4);
    for (int i = 0; i < 6; i++) {
        GtkWidget *tb = gtk_button_new();
        gtk_widget_add_css_class(tb, "emocon-swatch");
        gtk_widget_set_size_request(tb, 24, 24);
        gtk_widget_set_can_focus(tb, FALSE);
        GtkWidget *area = gtk_drawing_area_new();
        gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(area), 22);
        gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(area), 22);
        gtk_widget_set_halign(area, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(area, GTK_ALIGN_CENTER);
        g_object_set_data(G_OBJECT(area), "tone_idx", GINT_TO_POINTER(i));
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area), draw_tone_swatch, ctx, NULL);
        gtk_button_set_child(GTK_BUTTON(tb), area);
        g_object_set_data(G_OBJECT(tb), "tone", GINT_TO_POINTER(i));
        g_signal_connect(tb, "clicked", G_CALLBACK(on_tone_clicked), ctx);
        gtk_box_append(GTK_BOX(bar), tb);
        if (out_areas) out_areas[i] = area;
    }
    return bar;
}

static void on_search_clicked(GtkGestureClick *g, int n_press, double x, double y, gpointer data) {
    (void)n_press; (void)x; (void)y;
    AppCtx *ctx = (AppCtx *)data;
    ctx->search_active = true;
    unsigned long xid = get_window_xid(ctx);
    if (xid) {
        ctx->xid = xid;
        emocon_x11_set_accept_input(xid, true);
        emocon_x11_activate_window(xid, gtk_event_controller_get_current_event_time(GTK_EVENT_CONTROLLER(g)));
    }
    gtk_widget_grab_focus(ctx->search_entry);
}

static void on_search_changed(GtkEditable *ed, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *t = gtk_editable_get_text(ed);
    bool has = (t && t[0] != '\0');
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_SECONDARY, has ? "edit-clear-symbolic" : NULL);
    gtk_entry_set_icon_activatable(GTK_ENTRY(ctx->search_entry), GTK_ENTRY_ICON_SECONDARY, has);
    snprintf(ctx->query, sizeof(ctx->query), "%s", t ? t : "");
    rebuild_view(ctx, false);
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

static void sync_settings_ui(AppCtx *ctx) {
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
    redraw_tone_swatches(ctx);
    ctx->syncing_settings = false;
}

static void on_theme_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *t = (const char *)g_object_get_data(G_OBJECT(btn), "theme");
    snprintf(ctx->theme, sizeof(ctx->theme), "%s", t);
    b_set("theme", t);
    apply_theme(ctx);
    sync_settings_ui(ctx);
}

static void on_place_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *m = (const char *)g_object_get_data(G_OBJECT(btn), "place");
    snprintf(ctx->placement_mode, sizeof(ctx->placement_mode), "%s", m);
    b_set("placement_mode", m);
    sync_settings_ui(ctx);
}

static void on_limit_btn(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    const char *v = (const char *)g_object_get_data(G_OBJECT(btn), "limit");
    ctx->recent_limit = atoi(v);
    b_set("recent_limit", v);
    sync_settings_ui(ctx);
    rebuild_recents_in_place(ctx);
}

static void on_sw_expand(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->recents_expanded = gtk_switch_get_active(GTK_SWITCH(obj));
    b_set("recents_expanded", ctx->recents_expanded ? "1" : "0");
    rebuild_recents_in_place(ctx);
}

static void on_sw_close(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->close_on_pick = gtk_switch_get_active(GTK_SWITCH(obj));
    b_set("close_on_pick", ctx->close_on_pick ? "1" : "0");
}

static void on_sw_ontop(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)pspec;
    AppCtx *ctx = (AppCtx *)data;
    if (ctx->syncing_settings) return;
    ctx->always_on_top = gtk_switch_get_active(GTK_SWITCH(obj));
    b_set("always_on_top", ctx->always_on_top ? "1" : "0");
    if (ctx->xid) emocon_x11_set_window_states(ctx->xid, ctx->always_on_top, true);
}

static void on_export_saved(GObject *source, GAsyncResult *res, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    GFile *f = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, NULL);
    if (f) {
        char *p = g_file_get_path(f);
        if (p) {
            emocon_blood_export_backup((const uint8_t *)p, strlen(p));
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
            if (emocon_blood_import_backup((const uint8_t *)p, strlen(p))) {
                load_config_kv(ctx);
                apply_theme(ctx);
                sync_settings_ui(ctx);
                rebuild_view(ctx, false);
                gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Backup imported ✓");
            }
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
    b_set("clear_recents", "1");
    rebuild_view(ctx, false);
}

static void sync_cols_for_width(AppCtx *ctx, int w) {
    uint64_t packed = emocon_blood_grid_cols((uint64_t)(w > 0 ? w : 360));
    ctx->emoji_cols = (int)((packed >> 16) & 0xFF);
    ctx->kao_cols = (int)((packed >> 8) & 0xFF);
    ctx->sym_cols = (int)(packed & 0xFF);
}

static void on_reset_window(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    b_set("reset_window", "1");
    ctx->panel_w = 360; ctx->panel_h = 400;
    sync_cols_for_width(ctx, 360);
    gtk_window_set_default_size(GTK_WINDOW(ctx->win), 360, 400);
    if (ctx->xid) emocon_x11_resize_window(ctx->xid, 360, 400);
    rebuild_view(ctx, true);
}

static void on_settings_toggle(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    ctx->in_settings = !ctx->in_settings;
    dismiss_action_sheet(ctx);
    if (ctx->in_settings) {
        gtk_widget_add_css_class(ctx->settings_btn, "active");
        sync_settings_ui(ctx);
    } else {
        gtk_widget_remove_css_class(ctx->settings_btn, "active");
    }
    update_tab_indicators(ctx);
    gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), ctx->in_settings ? "settings" : "main");
    bool is_emoji = (strcmp(ctx->page, "emoji") == 0);
    gtk_widget_set_visible(ctx->cat_bar, !ctx->in_settings && is_emoji);
    gtk_widget_set_visible(ctx->chip_bar, !ctx->in_settings && !is_emoji);
    gtk_widget_set_visible(ctx->search_entry, !ctx->in_settings);
    if (ctx->in_settings) gtk_widget_set_visible(ctx->tone_bar, FALSE);
    else rebuild_view(ctx, true);
}

static void save_window_geometry(AppCtx *ctx) {
    if (ctx->xid) {
        int wx = 0, wy = 0;
        if (emocon_x11_get_window_pos(ctx->xid, &wx, &wy)) {
            char pbuf[48];
            snprintf(pbuf, sizeof(pbuf), "%d,%d", wx, wy);
            b_set("window_pos", pbuf);
            ctx->saved_x = wx; ctx->saved_y = wy; ctx->has_saved_pos = true;
            ctx->last_x = wx; ctx->last_y = wy;
        }
    }
    if (ctx->panel_w >= 300 && ctx->panel_h >= 300) {
        char sbuf[48];
        snprintf(sbuf, sizeof(sbuf), "%d,%d", ctx->panel_w, ctx->panel_h);
        b_set("window_size", sbuf);
        ctx->last_saved_w = ctx->panel_w;
        ctx->last_saved_h = ctx->panel_h;
    }
}

static void on_close_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    save_window_geometry(ctx);
    g_application_quit(G_APPLICATION(ctx->app));
}

static gboolean on_key_pressed(GtkEventControllerKey *ctrl, guint keyval, guint keycode, GdkModifierType state, gpointer data) {
    (void)ctrl; (void)keycode;
    AppCtx *ctx = (AppCtx *)data;
    if ((state & GDK_CONTROL_MASK) && (keyval == GDK_KEY_q || keyval == GDK_KEY_Q)) {
        save_window_geometry(ctx);
        g_application_quit(G_APPLICATION(ctx->app));
        return TRUE;
    }
    if (keyval == GDK_KEY_Escape) {
        if (ctx->sheet_revealer && gtk_revealer_get_reveal_child(GTK_REVEALER(ctx->sheet_revealer))) {
            dismiss_action_sheet(ctx);
            return TRUE;
        }
        if (ctx->in_settings) {
            on_settings_toggle(NULL, ctx);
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
            /* 2nd Esc: leave search entry cleanly while keeping window active so a
             * 3rd Esc immediately closes Emocon (picking an item still refocuses the
             * previous app seamlessly via deliver_text). */
            gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
            ctx->search_active = false;
            return TRUE;
        }
        save_window_geometry(ctx);
        g_application_quit(G_APPLICATION(ctx->app));
        return TRUE;
    }
    return FALSE;
}

static void draw_resize_grip(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, 0.45);
    cairo_set_line_width(cr, 1.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    double offs[3] = { 4.0, 8.0, 12.0 };
    for (int i = 0; i < 3; i++) {
        cairo_move_to(cr, w - offs[i], h - 1.5);
        cairo_line_to(cr, w - 1.5, h - offs[i]);
    }
    cairo_stroke(cr);
}

static void on_grip_pressed(GtkGestureClick *g, int n_press, double x, double y, gpointer data) {
    (void)x; (void)y;
    AppCtx *ctx = (AppCtx *)data;
    if (n_press == 2) {
        on_reset_window(NULL, ctx);
        return;
    }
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
    if (!ctx->win || !gtk_widget_get_visible(ctx->win)) return G_SOURCE_CONTINUE;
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
            rebuild_view(ctx, true);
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
                b_set("window_size", sbuf);
                ctx->last_saved_w = ctx->panel_w;
                ctx->last_saved_h = ctx->panel_h;
            }
            if (ctx->pos_settled && (!ctx->has_saved_pos || ctx->last_x != ctx->saved_x || ctx->last_y != ctx->saved_y)) {
                char pbuf[48];
                snprintf(pbuf, sizeof(pbuf), "%d,%d", ctx->last_x, ctx->last_y);
                b_set("window_pos", pbuf);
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
        /* Always center on whichever screen Emocon was last closed on;
         * only fall back to pointer monitor when no saved position exists yet. */
        GdkRectangle mon;
        if (ctx->has_saved_pos
            && find_gdk_monitor_for_point(
                ctx->saved_x + ctx->panel_w / 2,
                ctx->saved_y + ctx->panel_h / 2,
                &mon)) {
            *out_x = mon.x + (mon.width - ctx->panel_w) / 2;
            *out_y = mon.y + (int)((mon.height - ctx->panel_h) * 0.38);
            return true;
        }
        if (got_mon && mw > 0 && mh > 0) {
            *out_x = mx + (mw - ctx->panel_w) / 2;
            *out_y = my + (int)((mh - ctx->panel_h) * 0.38);
            return true;
        }
        bool ok = false;
        if (emocon_x11_get_pointer_pos(&px, &py) && (px != 0 || py != 0)) {
            ok = find_gdk_monitor_for_point(px, py, &mon);
        }
        if (!ok) {
            ok = find_gdk_monitor_for_point(0, 0, &mon);
        }
        if (ok) {
            *out_x = mon.x + (mon.width - ctx->panel_w) / 2;
            *out_y = mon.y + (int)((mon.height - ctx->panel_h) * 0.38);
            return true;
        }
        return false;
    }

    /* "cursor" mode: prefer GNOME bridge pointer+monitor, else X11 pointer + GDK monitor */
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
    save_window_geometry((AppCtx *)data);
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

static GtkWidget *build_settings_view(AppCtx *ctx) {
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

    /* Header: Back pill + centered Settings title */
    GtkWidget *hdr = gtk_center_box_new();
    GtkWidget *back = gtk_button_new_with_label("← Back");
    gtk_widget_add_css_class(back, "emocon-action-pill");
    gtk_widget_set_can_focus(back, FALSE);
    g_signal_connect(back, "clicked", G_CALLBACK(on_settings_toggle), ctx);
    gtk_center_box_set_start_widget(GTK_CENTER_BOX(hdr), back);
    GtkWidget *stitle = gtk_label_new("Settings");
    gtk_widget_add_css_class(stitle, "emocon-settings-title");
    gtk_center_box_set_center_widget(GTK_CENTER_BOX(hdr), stitle);
    gtk_box_append(GTK_BOX(root), hdr);

    /* 1. Appearance */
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

    /* 2. Window placement */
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
        "Open centered on screen"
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

    /* 3. Behavior */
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

    /* 4. Default skin tone */
    GtkWidget *lbl_tone = gtk_label_new("Default skin tone");
    gtk_widget_add_css_class(lbl_tone, "emocon-section");
    gtk_label_set_xalign(GTK_LABEL(lbl_tone), 0.0f);
    gtk_box_append(GTK_BOX(root), lbl_tone);

    GtkWidget *tone_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(tone_card, "emocon-settings-card");
    gtk_box_append(GTK_BOX(tone_card), make_tone_strip(ctx, ctx->settings_tone_areas));
    gtk_box_append(GTK_BOX(root), tone_card);

    /* 5. Data & Backup */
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
    g_signal_connect(rst, "clicked", G_CALLBACK(on_reset_window), ctx);
    gtk_box_append(GTK_BOX(arow), rst);
    gtk_box_append(GTK_BOX(root), arow);

    /* Attribution inside Settings */
    GtkWidget *powered = gtk_label_new("Emocon 2.0 · Powered by Blood");
    gtk_widget_add_css_class(powered, "emocon-setting-desc");
    gtk_widget_set_halign(powered, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(powered, 8);
    gtk_box_append(GTK_BOX(root), powered);

    return sc;
}

static void on_activate(AdwApplication *app, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    load_config_kv(ctx);
    sync_cols_for_width(ctx, ctx->panel_w);

    ctx->win = adw_application_window_new(GTK_APPLICATION(app));
    gtk_window_set_title(GTK_WINDOW(ctx->win), "Emocon");
    gtk_window_set_default_size(GTK_WINDOW(ctx->win), ctx->panel_w, ctx->panel_h);
    gtk_widget_set_size_request(ctx->win, 320, 340);
    gtk_window_set_resizable(GTK_WINDOW(ctx->win), TRUE);
    gtk_window_set_decorated(GTK_WINDOW(ctx->win), FALSE);
    gtk_widget_add_css_class(ctx->win, "emocon-root");

    ctx->css_provider = gtk_css_provider_new();
    gtk_css_provider_load_from_path(ctx->css_provider, ctx->css_path);
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(ctx->css_provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    GFile *css_file = g_file_new_for_path(ctx->css_path);
    ctx->css_monitor = g_file_monitor_file(css_file, G_FILE_MONITOR_NONE, NULL, NULL);
    if (ctx->css_monitor) {
        g_signal_connect(ctx->css_monitor, "changed", G_CALLBACK(on_css_changed), ctx);
    }
    g_object_unref(css_file);

    apply_theme(ctx);

    GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(panel, "emocon-panel");
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(ctx->win), panel);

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

    ctx->settings_btn = gtk_button_new();
    gtk_widget_add_css_class(ctx->settings_btn, "emocon-closebtn");
    gtk_widget_set_size_request(ctx->settings_btn, 26, 26);
    gtk_widget_set_valign(ctx->settings_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_can_focus(ctx->settings_btn, FALSE);
    GtkWidget *gear_area = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(gear_area), 16);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(gear_area), 16);
    gtk_widget_set_halign(gear_area, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(gear_area, GTK_ALIGN_CENTER);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(gear_area), draw_title_gear, NULL, NULL);
    gtk_button_set_child(GTK_BUTTON(ctx->settings_btn), gear_area);
    g_signal_connect(ctx->settings_btn, "clicked", G_CALLBACK(on_settings_toggle), ctx);
    gtk_box_append(GTK_BOX(trow), ctx->settings_btn);

    GtkWidget *close_btn = gtk_button_new();
    gtk_widget_add_css_class(close_btn, "emocon-closebtn");
    gtk_widget_set_size_request(close_btn, 26, 26);
    gtk_widget_set_valign(close_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_can_focus(close_btn, FALSE);
    GtkWidget *close_area = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(close_area), 16);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(close_area), 16);
    gtk_widget_set_halign(close_area, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(close_area, GTK_ALIGN_CENTER);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(close_area), draw_title_close, NULL, NULL);
    gtk_button_set_child(GTK_BUTTON(close_btn), close_area);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_close_clicked), ctx);
    gtk_box_append(GTK_BOX(trow), close_btn);
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(handle), trow);
    gtk_box_append(GTK_BOX(panel), handle);

    /* Persistent top bar: Emoji | Kaomoji | Symbols (with active blue underline) */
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

    /* Inner emoji category bar (uniform 16x16 Cairo vector icons + active blue underline) */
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
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(icon), draw_cat_icon, GINT_TO_POINTER(i), NULL);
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

    /* Inner scrollable category chip bar for Kaomoji & Symbols */
    ctx->chip_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(ctx->chip_bar, "emocon-toolstrip");
    gtk_widget_set_margin_start(ctx->chip_bar, 10);
    gtk_widget_set_margin_end(ctx->chip_bar, 10);
    GtkWidget *c_left = make_vector_btn("emocon-scrollbtn", 24, 12, draw_chevron, GINT_TO_POINTER(-1));
    g_signal_connect(c_left, "clicked", G_CALLBACK(on_chip_scroll_left), ctx);
    gtk_box_append(GTK_BOX(ctx->chip_bar), c_left);

    ctx->chip_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(ctx->chip_scroll), GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(ctx->chip_scroll), FALSE);
    gtk_widget_set_hexpand(ctx->chip_scroll, TRUE);
    ctx->chip_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(ctx->chip_scroll), ctx->chip_box);
    gtk_box_append(GTK_BOX(ctx->chip_bar), ctx->chip_scroll);

    GtkWidget *c_right = make_vector_btn("emocon-scrollbtn", 24, 12, draw_chevron, GINT_TO_POINTER(1));
    g_signal_connect(c_right, "clicked", G_CALLBACK(on_chip_scroll_right), ctx);
    gtk_box_append(GTK_BOX(ctx->chip_bar), c_right);
    GtkEventController *chip_wheel = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    gtk_event_controller_set_propagation_phase(chip_wheel, GTK_PHASE_CAPTURE);
    g_signal_connect(chip_wheel, "scroll", G_CALLBACK(on_chip_wheel_scroll), ctx);
    gtk_widget_add_controller(ctx->chip_bar, chip_wheel);
    gtk_widget_set_visible(ctx->chip_bar, FALSE);
    gtk_box_append(GTK_BOX(panel), ctx->chip_bar);

    /* Search entry with magnifying glass + dynamic clear button */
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
    g_signal_connect(sc, "pressed", G_CALLBACK(on_search_clicked), ctx);
    gtk_widget_add_controller(ctx->search_entry, GTK_EVENT_CONTROLLER(sc));
    gtk_box_append(GTK_BOX(panel), ctx->search_entry);

    /* Skin tone strip (Cairo circular swatches with active blue ring) */
    ctx->tone_bar = make_tone_strip(ctx, ctx->tone_areas);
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

    ctx->settings_scroll = build_settings_view(ctx);
    gtk_stack_add_named(GTK_STACK(ctx->stack), wrap_with_thin_scrollbar(ctx, ctx->scroll), "main");
    gtk_stack_add_named(GTK_STACK(ctx->stack), wrap_with_thin_scrollbar(ctx, ctx->settings_scroll), "settings");
    gtk_box_append(GTK_BOX(panel), ctx->stack);

    /* Docked Action Sheet (right-click tones/tags/pin + custom snippet creator) */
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
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(grip), draw_resize_grip, NULL, NULL);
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
    } else {
        rebuild_view(ctx, false);
    }
    gtk_window_present(GTK_WINDOW(ctx->win));
}

int32_t emocon_host_run(
    const uint8_t *data_dir, size_t data_dir_len,
    const uint8_t *css_path, size_t css_path_len,
    const uint8_t *query, size_t query_len)
{
    if (getenv("DISPLAY")) {
        setenv("GDK_BACKEND", "x11", 0);
        unsetenv("EGL_PLATFORM");
    }

    AppCtx *ctx = g_new0(AppCtx, 1);
    ctx->data_dir = g_strndup((const char *)data_dir, data_dir_len);
    ctx->css_path = g_strndup((const char *)css_path, css_path_len);
    ctx->initial_query = g_strndup((const char *)query, query_len);
    snprintf(ctx->page, sizeof(ctx->page), "emoji");
    snprintf(ctx->active_cat, sizeof(ctx->active_cat), "%s", EMOJI_CATS[0]);
    ctx->emoji_cols = 6; ctx->kao_cols = 3; ctx->sym_cols = 6;
    ctx->section_widgets = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    ctx->view_buf = (uint8_t *)g_malloc(VIEW_BUF_CAP);

    GApplicationFlags app_flags = getenv("EMOCON_SELFTEST") ? G_APPLICATION_NON_UNIQUE : G_APPLICATION_DEFAULT_FLAGS;
    ctx->app = adw_application_new("io.github.reneshizzle.Emocon.Blood", app_flags);
    g_signal_connect(ctx->app, "activate", G_CALLBACK(on_activate), ctx);
    int status = g_application_run(G_APPLICATION(ctx->app), 0, NULL);

    emocon_ibus_restore_sync();
    if (ctx->css_monitor) g_object_unref(ctx->css_monitor);
    if (ctx->section_widgets) g_hash_table_destroy(ctx->section_widgets);
    g_object_unref(ctx->app);
    g_free(ctx->view_buf);
    g_free(ctx->data_dir);
    g_free(ctx->css_path);
    g_free(ctx->initial_query);
    g_free(ctx);
    return status;
}
