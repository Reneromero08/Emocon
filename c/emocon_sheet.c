/* Docked right-click Action Sheet (one-off skin tones, custom tags, pin/unpin,
 * custom snippet add/delete) for Emocon. */
#include "emocon_internal.h"

#include <stdio.h>
#include <string.h>

void emocon_dismiss_action_sheet(AppCtx *ctx) {
    if (!ctx->sheet_revealer) return;
    gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), FALSE);
    emocon_clear_box(ctx->sheet_card);
    ctx->sheet_pin_btn = NULL;
    ctx->sheet_tags_entry = NULL;
    ctx->sheet_add_text_entry = NULL;
    ctx->sheet_add_tags_entry = NULL;
    ctx->sheet_add_title_entry = NULL;
    ctx->sheet_add_cat_entry = NULL;
    ctx->sheet_add_body_view = NULL;
    if (ctx->search_active && ctx->query[0] == '\0') {
        ctx->search_active = false;
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
    }
}

static void on_sheet_close_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    emocon_dismiss_action_sheet((AppCtx *)data);
}

static void on_sheet_pin_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_queue_cmdf(ctx, "PIN\t%s\t%s", ctx->sheet_kind, ctx->sheet_val_id);
}

void emocon_on_sheet_pin_result(AppCtx *ctx, bool pinned) {
    if (ctx->sheet_pin_btn) {
        gtk_button_set_label(GTK_BUTTON(ctx->sheet_pin_btn), pinned ? "★ Unpin" : "★ Pin");
        if (pinned) gtk_widget_add_css_class(ctx->sheet_pin_btn, "pinned");
        else gtk_widget_remove_css_class(ctx->sheet_pin_btn, "pinned");
    }
    char msg[160];
    snprintf(msg, sizeof(msg), "%s  %s", ctx->sheet_chars, pinned ? "Pinned ★" : "Unpinned");
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
    if (strcmp(ctx->page, "emoji") == 0 && ctx->query[0] == '\0'
        && strcmp(ctx->active_cat, EMOJI_CATS[0]) == 0) {
        emocon_request_recents(ctx);
    }
}

static void on_sheet_delete_snippet(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (strcmp(ctx->sheet_kind, "clip") == 0) {
        emocon_queue_cmdf(ctx, "CLIP_DEL\t%s", ctx->sheet_val_id);
        emocon_dismiss_action_sheet(ctx);
        emocon_request_view(ctx, true);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Clipboard item deleted");
        return;
    }
    if (strcmp(ctx->sheet_kind, "snippet") == 0) {
        emocon_queue_cmdf(ctx, "DELSNIP\t%s", ctx->sheet_val_id);
    } else {
        emocon_queue_cmdf(ctx, "DEL\t%s", ctx->sheet_val_id);
    }
    emocon_dismiss_action_sheet(ctx);
    emocon_request_chips(ctx, ctx->page);
    emocon_request_view(ctx, true);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Custom snippet deleted");
}

static void on_sheet_save_clip_as_snippet(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_queue_cmdf(ctx, "CLIP_SAVE_SNIP\t%s", ctx->sheet_val_id);
    emocon_dismiss_action_sheet(ctx);
    emocon_request_chips(ctx, ctx->page);
    emocon_request_view(ctx, true);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Saved to Snippets ✓");
}

static void on_sheet_copy_clip_img(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_queue_cmdf(ctx, "CLIP_PICK_IMG\t%s", ctx->sheet_val_id);
    emocon_dismiss_action_sheet(ctx);
}

static void on_sheet_open_editor(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (strcmp(ctx->sheet_kind, "snippet") == 0) {
        emocon_queue_cmdf(ctx, "EDIT_SNIP\t%s", ctx->sheet_val_id);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Opened in editor — save to update");
    } else if (strcmp(ctx->sheet_kind, "clip_img") == 0) {
        emocon_queue_cmdf(ctx, "VIEW_CLIP_IMG\t%s", ctx->sheet_val_id);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Opened image in viewer");
    } else if (strcmp(ctx->sheet_kind, "clip") == 0) {
        emocon_queue_cmdf(ctx, "VIEW_CLIP\t%s", ctx->sheet_val_id);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Opened full text in editor");
    }
    emocon_dismiss_action_sheet(ctx);
}

typedef struct {
    AppCtx *ctx;
    char *hex;
    char *chars;
    int tone_idx;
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
    emocon_queue_cmdf(ctx, "TONE\t%s\t%d", d->hex, d->tone_idx);
    emocon_queue_cmdf(ctx, "RECENT\temoji\t%s", d->hex);
    char *txt = g_strdup(d->chars);
    emocon_dismiss_action_sheet(ctx);
    emocon_deliver_text(ctx, txt, false);
    g_free(txt);
    emocon_request_view(ctx, true);
}

static void on_sheet_save_tags(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->sheet_tags_entry) return;
    const char *tags = gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_tags_entry));
    emocon_queue_cmdf(ctx, "TAGS\t%s\t%s", ctx->sheet_val_id, tags ? tags : "");
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Custom search tags saved ✓");
    emocon_dismiss_action_sheet(ctx);
}

static void on_sheet_add_snippet_submit(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->sheet_add_text_entry) return;
    const char *txt = gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_text_entry));
    if (!txt || !*txt) return;
    const char *tags = ctx->sheet_add_tags_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_tags_entry)) : "";
    emocon_queue_cmdf(ctx, "ADD\t%s\t%s", txt, tags ? tags : "");
    emocon_dismiss_action_sheet(ctx);
    emocon_request_chips(ctx, ctx->page);
    emocon_request_view(ctx, false);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Custom snippet added ✓");
}

void emocon_request_item_sheet(AppCtx *ctx, const char *kind, const char *val_id, const char *chars, const char *hover) {
    snprintf(ctx->sheet_kind, sizeof(ctx->sheet_kind), "%s", kind);
    snprintf(ctx->sheet_val_id, sizeof(ctx->sheet_val_id), "%s", val_id);
    snprintf(ctx->sheet_chars, sizeof(ctx->sheet_chars), "%s", chars);
    snprintf(ctx->sheet_hover, sizeof(ctx->sheet_hover), "%s", hover);
    emocon_queue_cmdf(ctx, "INFO\t%s\t%s\t%s\t%s", kind, val_id, chars, hover);
}

static void on_sheet_save_meta(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->sheet_add_title_entry) return;
    const char *nt = gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_title_entry));
    const char *cat = ctx->sheet_add_cat_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_cat_entry)) : "";
    const char *tags = ctx->sheet_tags_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_tags_entry)) : "";
    if (!nt || !*nt) return;
    if (strcmp(ctx->sheet_kind, "clip") == 0 || strcmp(ctx->sheet_kind, "clip_img") == 0) {
        emocon_queue_cmdf(ctx, "CLIP_SAVE_SNIP\t%s\t%s\t%s\t%s",
            ctx->sheet_val_id, nt, (cat && *cat) ? cat : (strcmp(ctx->sheet_kind, "clip_img") == 0 ? "Images" : "Clipboard"), tags ? tags : "");
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Saved as named snippet ✓");
    } else {
        emocon_queue_cmdf(ctx, "RENAMESNIP\t%s\t%s\t%s\t%s",
            ctx->sheet_val_id, nt, (cat && *cat) ? cat : "AI Prompts", tags ? tags : "");
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Snippet details updated ✓");
    }
    emocon_dismiss_action_sheet(ctx);
    emocon_request_chips(ctx, "snippets");
    emocon_request_view(ctx, true);
}

void emocon_populate_item_sheet(AppCtx *ctx, char *info_buf) {
    bool pinned = false, is_custom = false;
    char tags_csv[512] = "";
    char cat_val[128] = "";
    char var_hex[8][64];
    char var_chars[8][64];
    int n_vars = 0;

    char *sp = NULL;
    for (char *line = strtok_r(info_buf, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
        if (strncmp(line, "PIN\t", 4) == 0) pinned = (line[4] == '1');
        else if (strncmp(line, "CUSTOM\t", 7) == 0) is_custom = (line[7] == '1');
        else if (strncmp(line, "CAT\t", 4) == 0) snprintf(cat_val, sizeof(cat_val), "%s", line + 4);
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

    emocon_clear_box(ctx->sheet_card);
    ctx->sheet_pin_btn = NULL;
    ctx->sheet_tags_entry = NULL;
    ctx->sheet_add_text_entry = NULL;
    ctx->sheet_add_tags_entry = NULL;
    ctx->sheet_add_title_entry = NULL;
    ctx->sheet_add_cat_entry = NULL;
    ctx->sheet_add_body_view = NULL;

    if (strcmp(ctx->sheet_kind, "snippet") == 0 || strcmp(ctx->sheet_kind, "snippet_img") == 0
        || strcmp(ctx->sheet_kind, "clip") == 0 || strcmp(ctx->sheet_kind, "clip_img") == 0) {
        bool is_clip = (strcmp(ctx->sheet_kind, "clip") == 0 || strcmp(ctx->sheet_kind, "clip_img") == 0);
        bool is_clip_img = (strcmp(ctx->sheet_kind, "clip_img") == 0);
        GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *tlbl = gtk_label_new(is_clip_img ? "Save image as snippet" : (is_clip ? "Save as named snippet" : "Edit snippet details"));
        gtk_widget_add_css_class(tlbl, "emocon-sheet-title");
        gtk_label_set_xalign(GTK_LABEL(tlbl), 0.0f);
        gtk_widget_set_hexpand(tlbl, TRUE);
        gtk_box_append(GTK_BOX(hdr), tlbl);
        GtkWidget *xbtn = emocon_make_vector_btn("emocon-sheet-close", 24, 14, emocon_draw_title_close, NULL);
        g_signal_connect(xbtn, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
        gtk_box_append(GTK_BOX(hdr), xbtn);
        gtk_box_append(GTK_BOX(ctx->sheet_card), hdr);

        GtkWidget *row1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *et = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(et), "Title");
        if (!is_clip) gtk_editable_set_text(GTK_EDITABLE(et), ctx->sheet_val_id);
        gtk_widget_add_css_class(et, "emocon-search");
        gtk_widget_add_css_class(et, "emocon-tags-entry");
        gtk_widget_set_hexpand(et, TRUE);
        gtk_widget_set_size_request(et, -1, 30);
        GtkGesture *ct = gtk_gesture_click_new();
        gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(ct), GTK_PHASE_CAPTURE);
        g_signal_connect(ct, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
        gtk_widget_add_controller(et, GTK_EVENT_CONTROLLER(ct));
        g_signal_connect(et, "activate", G_CALLBACK(on_sheet_save_meta), ctx);
        ctx->sheet_add_title_entry = et;
        gtk_box_append(GTK_BOX(row1), et);

        GtkWidget *ec = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(ec), "Category");
        gtk_editable_set_text(GTK_EDITABLE(ec), is_clip_img ? "Images" : (is_clip ? "Clipboard" : (cat_val[0] ? cat_val : "AI Prompts")));
        gtk_widget_add_css_class(ec, "emocon-search");
        gtk_widget_add_css_class(ec, "emocon-tags-entry");
        gtk_widget_set_size_request(ec, 108, 30);
        GtkGesture *cc = gtk_gesture_click_new();
        gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cc), GTK_PHASE_CAPTURE);
        g_signal_connect(cc, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
        gtk_widget_add_controller(ec, GTK_EVENT_CONTROLLER(cc));
        g_signal_connect(ec, "activate", G_CALLBACK(on_sheet_save_meta), ctx);
        ctx->sheet_add_cat_entry = ec;
        gtk_box_append(GTK_BOX(row1), ec);
        gtk_box_append(GTK_BOX(ctx->sheet_card), row1);

        GtkWidget *row2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *eg = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(eg), "Search tags (comma-separated)");
        if (!is_clip && tags_csv[0]) gtk_editable_set_text(GTK_EDITABLE(eg), tags_csv);
        gtk_widget_add_css_class(eg, "emocon-search");
        gtk_widget_add_css_class(eg, "emocon-tags-entry");
        gtk_widget_set_hexpand(eg, TRUE);
        gtk_widget_set_size_request(eg, -1, 30);
        GtkGesture *cg = gtk_gesture_click_new();
        gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cg), GTK_PHASE_CAPTURE);
        g_signal_connect(cg, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
        gtk_widget_add_controller(eg, GTK_EVENT_CONTROLLER(cg));
        g_signal_connect(eg, "activate", G_CALLBACK(on_sheet_save_meta), ctx);
        ctx->sheet_tags_entry = eg;
        gtk_box_append(GTK_BOX(row2), eg);

        GtkWidget *sbtn = gtk_button_new_with_label("Save");
        gtk_widget_add_css_class(sbtn, "emocon-action-pill");
        gtk_widget_set_can_focus(sbtn, FALSE);
        g_signal_connect(sbtn, "clicked", G_CALLBACK(on_sheet_save_meta), ctx);
        gtk_box_append(GTK_BOX(row2), sbtn);
        gtk_box_append(GTK_BOX(ctx->sheet_card), row2);

        gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), TRUE);
        emocon_activate_window_for_typing(ctx, 0);
        gtk_widget_grab_focus(et);
        return;
    }

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    char tbuf[320];
    snprintf(tbuf, sizeof(tbuf), "%s  %s", ctx->sheet_chars, ctx->sheet_hover);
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
    ctx->sheet_pin_btn = pin_btn;
    gtk_box_append(GTK_BOX(hdr), pin_btn);

    if (is_custom) {
        GtkWidget *del_btn = gtk_button_new_with_label("Delete");
        gtk_widget_add_css_class(del_btn, "emocon-danger-pill");
        gtk_widget_set_can_focus(del_btn, FALSE);
        g_signal_connect(del_btn, "clicked", G_CALLBACK(on_sheet_delete_snippet), ctx);
        gtk_box_append(GTK_BOX(hdr), del_btn);
    }

    GtkWidget *xbtn = emocon_make_vector_btn("emocon-sheet-close", 24, 14, emocon_draw_title_close, NULL);
    g_signal_connect(xbtn, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
    gtk_box_append(GTK_BOX(hdr), xbtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), hdr);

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
            td->tone_idx = i;
            g_signal_connect_data(tb, "clicked", G_CALLBACK(on_sheet_tone_pick), td, tone_pick_free, 0);
            gtk_box_append(GTK_BOX(trow), tb);
        }
        gtk_box_append(GTK_BOX(ctx->sheet_card), trow);
    }

    if (strcmp(ctx->sheet_kind, "emoji") == 0) {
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
        g_signal_connect(tc, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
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

void emocon_open_add_snippet_sheet(AppCtx *ctx) {
    emocon_clear_box(ctx->sheet_card);
    ctx->sheet_pin_btn = NULL;
    ctx->sheet_tags_entry = NULL;

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *tlbl = gtk_label_new("Add custom kaomoji / snippet");
    gtk_widget_add_css_class(tlbl, "emocon-sheet-title");
    gtk_label_set_xalign(GTK_LABEL(tlbl), 0.0f);
    gtk_widget_set_hexpand(tlbl, TRUE);
    gtk_box_append(GTK_BOX(hdr), tlbl);

    GtkWidget *xbtn = emocon_make_vector_btn("emocon-sheet-close", 24, 14, emocon_draw_title_close, NULL);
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
    g_signal_connect(c1, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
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
    g_signal_connect(c2, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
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
    emocon_activate_window_for_typing(ctx, 0);
    gtk_widget_grab_focus(e1);
}

static char *escape_tsv_str(const char *s) {
    GString *out = g_string_new("");
    if (s) {
        for (const char *p = s; *p; p++) {
            if (*p == '\\') g_string_append(out, "\\\\");
            else if (*p == '\n') g_string_append(out, "\\n");
            else if (*p == '\r') continue;
            else if (*p == '\t') g_string_append(out, "\\t");
            else g_string_append_c(out, *p);
        }
    }
    return g_string_free(out, FALSE);
}

static void on_sheet_add_text_snippet_submit(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->sheet_add_title_entry || !ctx->sheet_add_body_view) return;
    const char *title = gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_title_entry));
    const char *cat = ctx->sheet_add_cat_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_cat_entry)) : "AI Prompts";
    const char *tags = ctx->sheet_add_tags_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_tags_entry)) : "";
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(ctx->sheet_add_body_view));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buf, &start, &end);
    char *body = gtk_text_buffer_get_text(buf, &start, &end, FALSE);
    if (!title || !*title || !body || !*body) {
        g_free(body);
        return;
    }
    char *et = escape_tsv_str(title);
    char *ec = escape_tsv_str((cat && *cat) ? cat : "AI Prompts");
    char *eg = escape_tsv_str(tags ? tags : "");
    char *eb = escape_tsv_str(body);
    emocon_queue_cmdf(ctx, "ADDSNIP\t%s\t%s\t%s\t%s", et, ec, eg, eb);
    g_free(et); g_free(ec); g_free(eg); g_free(eb); g_free(body);
    emocon_dismiss_action_sheet(ctx);
    emocon_request_chips(ctx, "snippets");
    emocon_request_view(ctx, false);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Text snippet saved ✓");
}

void emocon_open_add_text_snippet_sheet(AppCtx *ctx) {
    emocon_clear_box(ctx->sheet_card);
    ctx->sheet_pin_btn = NULL;
    ctx->sheet_tags_entry = NULL;
    ctx->sheet_add_text_entry = NULL;

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *tlbl = gtk_label_new("Add snippet");
    gtk_widget_add_css_class(tlbl, "emocon-sheet-title");
    gtk_label_set_xalign(GTK_LABEL(tlbl), 0.0f);
    gtk_widget_set_hexpand(tlbl, TRUE);
    gtk_box_append(GTK_BOX(hdr), tlbl);

    GtkWidget *xbtn = emocon_make_vector_btn("emocon-sheet-close", 24, 14, emocon_draw_title_close, NULL);
    g_signal_connect(xbtn, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
    gtk_box_append(GTK_BOX(hdr), xbtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), hdr);

    GtkWidget *row1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *et = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(et), "Title (e.g. Code Review)");
    gtk_widget_add_css_class(et, "emocon-search");
    gtk_widget_add_css_class(et, "emocon-tags-entry");
    gtk_widget_set_hexpand(et, TRUE);
    gtk_widget_set_size_request(et, -1, 30);
    GtkGesture *ct = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(ct), GTK_PHASE_CAPTURE);
    g_signal_connect(ct, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(et, GTK_EVENT_CONTROLLER(ct));
    ctx->sheet_add_title_entry = et;
    gtk_box_append(GTK_BOX(row1), et);

    GtkWidget *ec = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(ec), "AI Prompts");
    gtk_entry_set_placeholder_text(GTK_ENTRY(ec), "Category");
    gtk_widget_add_css_class(ec, "emocon-search");
    gtk_widget_add_css_class(ec, "emocon-tags-entry");
    gtk_widget_set_size_request(ec, 110, 30);
    GtkGesture *cc = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cc), GTK_PHASE_CAPTURE);
    g_signal_connect(cc, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(ec, GTK_EVENT_CONTROLLER(cc));
    ctx->sheet_add_cat_entry = ec;
    gtk_box_append(GTK_BOX(row1), ec);
    gtk_box_append(GTK_BOX(ctx->sheet_card), row1);

    GtkWidget *sw = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(sw, -1, 78);
    gtk_widget_add_css_class(sw, "emocon-snippet-editor-wrap");
    GtkWidget *tv = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(tv, "emocon-snippet-editor");
    GtkGesture *cb = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cb), GTK_PHASE_CAPTURE);
    g_signal_connect(cb, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(tv, GTK_EVENT_CONTROLLER(cb));
    ctx->sheet_add_body_view = tv;
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), tv);
    gtk_box_append(GTK_BOX(ctx->sheet_card), sw);

    GtkWidget *row2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *eg = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(eg), "Search tags (optional, comma-separated)");
    gtk_widget_add_css_class(eg, "emocon-search");
    gtk_widget_add_css_class(eg, "emocon-tags-entry");
    gtk_widget_set_hexpand(eg, TRUE);
    gtk_widget_set_size_request(eg, -1, 30);
    GtkGesture *cg = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cg), GTK_PHASE_CAPTURE);
    g_signal_connect(cg, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(eg, GTK_EVENT_CONTROLLER(cg));
    g_signal_connect(eg, "activate", G_CALLBACK(on_sheet_add_text_snippet_submit), ctx);
    ctx->sheet_add_tags_entry = eg;
    gtk_box_append(GTK_BOX(row2), eg);

    GtkWidget *abtn = gtk_button_new_with_label("Save");
    gtk_widget_add_css_class(abtn, "emocon-action-pill");
    gtk_widget_set_can_focus(abtn, FALSE);
    g_signal_connect(abtn, "clicked", G_CALLBACK(on_sheet_add_text_snippet_submit), ctx);
    gtk_box_append(GTK_BOX(row2), abtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), row2);

    gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), TRUE);
    emocon_activate_window_for_typing(ctx, 0);
    gtk_widget_grab_focus(et);
}
