/* Cairo vector icons, circular skin-tone swatches, resize grip, and
 * interactive hover-expanding overlay scrollbar for Emocon. */
#include "emocon_internal.h"

#include <math.h>
#include <string.h>
#ifdef __linux__
#include <ibus.h>
#endif
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const double TONE_RGB[6][3] = {
    { 255.0 / 255.0, 200.0 / 255.0,  61.0 / 255.0 },
    { 247.0 / 255.0, 215.0 / 255.0, 196.0 / 255.0 },
    { 216.0 / 255.0, 176.0 / 255.0, 148.0 / 255.0 },
    { 187.0 / 255.0, 145.0 / 255.0, 103.0 / 255.0 },
    { 142.0 / 255.0,  86.0 / 255.0,  46.0 / 255.0 },
    {  97.0 / 255.0,  61.0 / 255.0,  48.0 / 255.0 },
};

void emocon_draw_title_gear(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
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

void emocon_draw_chip_plus(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    gdk_cairo_set_source_rgba(cr, &c);
    double cx = w * 0.5, cy = h * 0.5;
    double r = MIN(w, h) * 0.4;
    cairo_set_line_width(cr, 1.5);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, cx - r, cy); cairo_line_to(cr, cx + r, cy);
    cairo_move_to(cr, cx, cy - r); cairo_line_to(cr, cx, cy + r);
    cairo_stroke(cr);
}

void emocon_draw_title_close(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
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

void emocon_draw_back_arrow(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.45);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    /* Shaft */
    cairo_move_to(cr, cx + 4.5, cy);
    cairo_line_to(cr, cx - 4.5, cy);
    /* Arrowhead */
    cairo_move_to(cr, cx - 1.2, cy - 3.3);
    cairo_line_to(cr, cx - 4.5, cy);
    cairo_line_to(cr, cx - 1.2, cy + 3.3);
    cairo_stroke(cr);
}

void emocon_draw_icon_pin(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    bool filled = (GPOINTER_TO_INT(data) != 0);
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.2);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    for (int i = 0; i < 10; i++) {
        double r = (i % 2 == 0) ? 5.0 : 2.2;
        double a = -M_PI / 2.0 + i * (M_PI / 5.0);
        double px = cx + cos(a) * r, py = cy + sin(a) * r;
        if (i == 0) cairo_move_to(cr, px, py);
        else cairo_line_to(cr, px, py);
    }
    cairo_close_path(cr);
    if (filled) cairo_fill_preserve(cr);
    cairo_stroke(cr);
}

void emocon_draw_icon_edit(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    /* Pencil diagonal */
    cairo_move_to(cr, cx - 4.2, cy + 4.2);
    cairo_line_to(cr, cx - 3.3, cy + 1.1);
    cairo_line_to(cr, cx + 2.2, cy - 4.4);
    cairo_line_to(cr, cx + 4.4, cy - 2.2);
    cairo_line_to(cr, cx - 1.1, cy + 3.3);
    cairo_close_path(cr);
    cairo_stroke(cr);
}

void emocon_draw_icon_view(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    /* Eye almond */
    cairo_move_to(cr, cx - 5.2, cy);
    cairo_curve_to(cr, cx - 2.4, cy - 3.8, cx + 2.4, cy - 3.8, cx + 5.2, cy);
    cairo_curve_to(cr, cx + 2.4, cy + 3.8, cx - 2.4, cy + 3.8, cx - 5.2, cy);
    cairo_stroke(cr);
    /* Pupil */
    cairo_arc(cr, cx, cy, 1.6, 0, 2.0 * M_PI);
    cairo_fill(cr);
}

void emocon_draw_icon_save(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    /* Bookmark ribbon */
    cairo_move_to(cr, cx - 3.4, cy - 4.6);
    cairo_line_to(cr, cx + 3.4, cy - 4.6);
    cairo_line_to(cr, cx + 3.4, cy + 4.6);
    cairo_line_to(cr, cx, cy + 2.1);
    cairo_line_to(cr, cx - 3.4, cy + 4.6);
    cairo_close_path(cr);
    cairo_stroke(cr);
}

void emocon_draw_icon_trash(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    /* Lid + handle */
    cairo_move_to(cr, cx - 4.4, cy - 2.8);
    cairo_line_to(cr, cx + 4.4, cy - 2.8);
    cairo_move_to(cr, cx - 1.6, cy - 2.8);
    cairo_line_to(cr, cx - 1.6, cy - 4.4);
    cairo_line_to(cr, cx + 1.6, cy - 4.4);
    cairo_line_to(cr, cx + 1.6, cy - 2.8);
    /* Bin body */
    cairo_move_to(cr, cx - 3.3, cy - 2.8);
    cairo_line_to(cr, cx - 2.7, cy + 4.5);
    cairo_line_to(cr, cx + 2.7, cy + 4.5);
    cairo_line_to(cr, cx + 3.3, cy - 2.8);
    cairo_stroke(cr);
}

void emocon_draw_icon_undo(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.3);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    /* Curved arrow pointing left */
    cairo_move_to(cr, cx - 4.4, cy - 1.2);
    cairo_line_to(cr, cx + 0.8, cy - 1.2);
    cairo_arc(cr, cx + 0.8, cy + 1.4, 2.6, -M_PI / 2.0, M_PI / 2.0);
    cairo_line_to(cr, cx - 1.4, cy + 4.0);
    cairo_stroke(cr);
    /* Arrowhead */
    cairo_move_to(cr, cx - 2.2, cy - 3.6);
    cairo_line_to(cr, cx - 4.6, cy - 1.2);
    cairo_line_to(cr, cx - 2.2, cy + 1.2);
    cairo_stroke(cr);
}

void emocon_draw_icon_redo(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.3);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    /* Curved arrow pointing right */
    cairo_move_to(cr, cx + 4.4, cy - 1.2);
    cairo_line_to(cr, cx - 0.8, cy - 1.2);
    cairo_arc_negative(cr, cx - 0.8, cy + 1.4, 2.6, -M_PI / 2.0, M_PI / 2.0);
    cairo_line_to(cr, cx + 1.4, cy + 4.0);
    cairo_stroke(cr);
    /* Arrowhead */
    cairo_move_to(cr, cx + 2.2, cy - 3.6);
    cairo_line_to(cr, cx + 4.6, cy - 1.2);
    cairo_line_to(cr, cx + 2.2, cy + 1.2);
    cairo_stroke(cr);
}

void emocon_draw_card_eye(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    emocon_draw_icon_view(area, cr, w, h, data);
}

void emocon_draw_card_restore(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    emocon_draw_icon_undo(area, cr, w, h, data);
}

void emocon_draw_card_archive(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_rectangle(cr, cx - 5.0, cy - 4.2, 10.0, 2.5);
    cairo_move_to(cr, cx - 4.0, cy - 1.7);
    cairo_line_to(cr, cx - 4.0, cy + 4.2);
    cairo_line_to(cr, cx + 4.0, cy + 4.2);
    cairo_line_to(cr, cx + 4.0, cy - 1.7);
    cairo_move_to(cr, cx - 1.3, cy + 0.6);
    cairo_line_to(cr, cx + 1.3, cy + 0.6);
    cairo_stroke(cr);
}

void emocon_draw_card_note(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    cairo_set_line_width(cr, 1.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    /* Lined note with a folded lower corner. */
    cairo_move_to(cr, cx - 4.0, cy - 4.6);
    cairo_line_to(cr, cx + 4.0, cy - 4.6);
    cairo_line_to(cr, cx + 4.0, cy + 1.4);
    cairo_line_to(cr, cx + 0.8, cy + 4.6);
    cairo_line_to(cr, cx - 4.0, cy + 4.6);
    cairo_close_path(cr);
    cairo_move_to(cr, cx + 0.8, cy + 4.6);
    cairo_line_to(cr, cx + 0.8, cy + 1.4);
    cairo_line_to(cr, cx + 4.0, cy + 1.4);
    cairo_move_to(cr, cx - 1.9, cy - 2.2);
    cairo_line_to(cr, cx + 1.9, cy - 2.2);
    cairo_move_to(cr, cx - 1.9, cy);
    cairo_line_to(cr, cx, cy);
    cairo_stroke(cr);
}

void emocon_draw_icon_grip(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    (void)data;
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    double cx = w / 2.0, cy = h / 2.0;
    const double xs[2] = { -2.0, 2.0 };
    const double ys[3] = { -3.6, 0.0, 3.6 };
    for (int ix = 0; ix < 2; ix++) {
        for (int iy = 0; iy < 3; iy++) {
            cairo_arc(cr, cx + xs[ix], cy + ys[iy], 1.15, 0, 2.0 * M_PI);
            cairo_fill(cr);
        }
    }
}

void emocon_draw_chevron(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    int dir = GPOINTER_TO_INT(data);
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

GtkWidget *emocon_make_vector_btn(const char *css_class, int btn_sz, int icon_sz, GtkDrawingAreaDrawFunc fn, gpointer fn_data) {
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

void emocon_draw_cat_icon(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    int idx = GPOINTER_TO_INT(data);
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(area), &c);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    cairo_set_line_width(cr, 1.35);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    double cx = w / 2.0, cy = h / 2.0;

    if (idx == 0) {
        cairo_arc(cr, cx, cy, 6.2, 0, 2.0 * M_PI);
        cairo_stroke(cr);
        cairo_arc(cr, cx - 2.1, cy - 1.4, 0.85, 0, 2.0 * M_PI); cairo_fill(cr);
        cairo_arc(cr, cx + 2.1, cy - 1.4, 0.85, 0, 2.0 * M_PI); cairo_fill(cr);
        cairo_arc(cr, cx, cy + 0.3, 3.2, 0.22 * M_PI, 0.78 * M_PI);
        cairo_stroke(cr);
    } else if (idx == 1) {
        cairo_arc(cr, cx, cy - 2.6, 2.5, 0, 2.0 * M_PI);
        cairo_stroke(cr);
        cairo_arc(cr, cx, cy + 6.4, 5.2, 1.15 * M_PI, 1.85 * M_PI);
        cairo_stroke(cr);
    } else if (idx == 2) {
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
        cairo_move_to(cr, cx, cy + 5.2);
        cairo_curve_to(cr, cx - 6.8, cy + 1.2, cx - 6.8, cy - 5.0, cx - 3.0, cy - 5.0);
        cairo_curve_to(cr, cx - 1.1, cy - 5.0, cx, cy - 3.4, cx, cy - 2.2);
        cairo_curve_to(cr, cx, cy - 3.4, cx + 1.1, cy - 5.0, cx + 3.0, cy - 5.0);
        cairo_curve_to(cr, cx + 6.8, cy - 5.0, cx + 6.8, cy + 1.2, cx, cy + 5.2);
        cairo_stroke(cr);
    }
}

static void get_accent_rgb(const char *accent, double *r, double *g, double *b) {
    if (accent && strcmp(accent, "blue") == 0)        { *r = 0.22; *g = 0.74; *b = 0.97; return; }
    if (accent && strcmp(accent, "purple") == 0)      { *r = 0.66; *g = 0.33; *b = 0.97; return; }
    if (accent && strcmp(accent, "green") == 0)       { *r = 0.13; *g = 0.77; *b = 0.37; return; }
    if (accent && strcmp(accent, "amber") == 0)       { *r = 0.96; *g = 0.62; *b = 0.04; return; }
    /* Default: exact Emocon logo crimson #C81E32 */
    *r = 200.0 / 255.0; *g = 30.0 / 255.0; *b = 50.0 / 255.0;
}

static void draw_tone_swatch(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(area), "tone_idx"));
    double cx = w / 2.0, cy = h / 2.0;
    cairo_arc(cr, cx, cy, 7.4, 0, 2.0 * M_PI);
    cairo_set_source_rgb(cr, TONE_RGB[idx][0], TONE_RGB[idx][1], TONE_RGB[idx][2]);
    cairo_fill(cr);
    if (ctx->tone_index == idx) {
        double ar, ag, ab;
        get_accent_rgb(ctx->accent, &ar, &ag, &ab);
        cairo_arc(cr, cx, cy, 9.2, 0, 2.0 * M_PI);
        cairo_set_source_rgb(cr, ar, ag, ab);
        cairo_set_line_width(cr, 2.0);
        cairo_stroke(cr);
    }
}

void emocon_redraw_tone_swatches(AppCtx *ctx) {
    for (int i = 0; i < 6; i++) {
        if (ctx->tone_areas[i]) gtk_widget_queue_draw(ctx->tone_areas[i]);
        if (ctx->settings_tone_areas[i]) gtk_widget_queue_draw(ctx->settings_tone_areas[i]);
    }
}

GtkWidget *emocon_make_tone_strip(AppCtx *ctx, GtkWidget **out_areas) {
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
        g_signal_connect(tb, "clicked", G_CALLBACK(emocon_on_tone_clicked), ctx);
        gtk_box_append(GTK_BOX(bar), tb);
        if (out_areas) out_areas[i] = area;
    }
    return bar;
}

void emocon_draw_resize_grip(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) {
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

/* Interactive hover-expanding Cairo overlay scrollbar */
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
        double ar, ag, ab;
        get_accent_rgb(so->ctx->accent, &ar, &ag, &ab);
        cairo_set_source_rgba(cr, ar, ag, ab, 0.88);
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

GtkWidget *emocon_wrap_with_thin_scrollbar(AppCtx *ctx, GtkWidget *sw) {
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

uint64_t emocon_host_count_unknown_glyphs(const uint8_t *chars, size_t len) {
    static cairo_surface_t *surf = NULL;
    static cairo_t *cr = NULL;
    static PangoLayout *layout = NULL;
    if (!layout) {
        surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 64, 64);
        cr = cairo_create(surf);
        layout = pango_cairo_create_layout(cr);
        PangoFontDescription *desc = pango_font_description_from_string("Noto Color Emoji 24");
        pango_layout_set_font_description(layout, desc);
        pango_font_description_free(desc);
        /* Disable font fallback so Unifont Upper hex-box tofu glyphs don't mask missing emojis */
        PangoAttrList *attrs = pango_attr_list_new();
        pango_attr_list_insert(attrs, pango_attr_fallback_new(FALSE));
        pango_layout_set_attributes(layout, attrs);
        pango_attr_list_unref(attrs);
    }
    pango_layout_set_text(layout, (const char *)chars, (int)len);
    int unk = pango_layout_get_unknown_glyphs_count(layout);
    return unk > 0 ? (uint64_t)unk : 0;
}

uint64_t emocon_host_load_cldr_tsv(const uint8_t *dict_path, size_t path_len, uint8_t *out, size_t out_cap) {
#ifdef __linux__
    if (!dict_path || path_len == 0 || !out || out_cap == 0) return 0;
    char *path = g_strndup((const char *)dict_path, path_len);
    if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
        g_free(path);
        return 0;
    }
    ibus_init();
    GSList *list = ibus_emoji_data_load(path);
    g_free(path);
    if (!list) return 0;
    GString *buf = g_string_sized_new(262144);
    for (GSList *l = list; l != NULL; l = l->next) {
        IBusEmojiData *ed = IBUS_EMOJI_DATA(l->data);
        const char *em = ibus_emoji_data_get_emoji(ed);
        if (!em || !*em) continue;
        const char *desc = ibus_emoji_data_get_description(ed);
        g_string_append(buf, em);
        g_string_append_c(buf, '\t');
        if (desc) g_string_append(buf, desc);
        g_string_append_c(buf, '\t');
        GSList *anns = ibus_emoji_data_get_annotations(ed);
        bool first = true;
        for (GSList *a = anns; a != NULL; a = a->next) {
            const char *s = (const char *)a->data;
            if (!s || !*s) continue;
            if (!first) g_string_append_c(buf, ',');
            g_string_append(buf, s);
            first = false;
        }
        g_string_append_c(buf, '\n');
    }
    g_slist_free_full(list, g_object_unref);
    size_t n = buf->len < out_cap ? buf->len : out_cap;
    memcpy(out, buf->str, n);
    g_string_free(buf, TRUE);
    return (uint64_t)n;
#else
    (void)dict_path; (void)path_len; (void)out; (void)out_cap;
    return 0;
#endif
}
