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
    ctx->sheet_gif_url_entry = NULL;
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
    const char *pk = (strcmp(ctx->sheet_kind, "snippet_img") == 0) ? "snippet" : ctx->sheet_kind;
    char *ev = emocon_escape_tsv(ctx->sheet_val_id);
    emocon_queue_cmdf(ctx, "PIN\t%s\t%s\t%d", pk, ev, ctx->sheet_pinned ? 0 : 1);
    g_free(ev);
}

void emocon_on_sheet_pin_result(AppCtx *ctx, bool pinned) {
    ctx->sheet_pinned = pinned;
    if (ctx->sheet_pin_btn) {
        gtk_button_set_label(GTK_BUTTON(ctx->sheet_pin_btn), pinned ? "★ Unpin" : "★ Pin");
        if (pinned) gtk_widget_add_css_class(ctx->sheet_pin_btn, "pinned");
        else gtk_widget_remove_css_class(ctx->sheet_pin_btn, "pinned");
    }
    char msg[160];
    if (strcmp(ctx->sheet_kind, "gif") == 0) {
        snprintf(msg, sizeof(msg), "%s", pinned ? "GIF pinned to Favorites ★" : "GIF unpinned");
    } else {
        snprintf(msg, sizeof(msg), "%s  %s", ctx->sheet_chars ? ctx->sheet_chars : "", pinned ? "Pinned ★" : "Unpinned");
    }
    emocon_utf8_truncate(msg, sizeof(msg) - 1);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg);
    if (strcmp(ctx->page, "gifs") == 0 || strcmp(ctx->page, "snippets") == 0) {
        emocon_request_view(ctx, true);
    } else if (strcmp(ctx->page, "emoji") == 0 && ctx->query[0] == '\0'
        && strcmp(ctx->active_cat, EMOJI_CATS[0]) == 0) {
        emocon_request_recents(ctx);
    }
}

static void on_sheet_snip_move_top(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_val_id) return;
    char *et = emocon_escape_tsv(ctx->sheet_val_id);
    g_free(ctx->pending_select_val_id);
    ctx->pending_select_val_id = g_strdup(ctx->sheet_val_id);
    emocon_queue_cmdf(ctx, "TOP_SNIP\t%s", et);
    g_free(et);
    emocon_dismiss_action_sheet(ctx);
    emocon_request_view(ctx, true);
}

static void on_sheet_snip_step(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_val_id) return;
    int dir = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "step_dir"));
    const char *filter_cat = (strcmp(ctx->page, "snippets") == 0 && ctx->query[0] == '\0')
        ? ctx->active_cat : "All";
    char *et = emocon_escape_tsv(ctx->sheet_val_id);
    char *ec = emocon_escape_tsv(filter_cat);
    g_free(ctx->pending_select_val_id);
    ctx->pending_select_val_id = g_strdup(ctx->sheet_val_id);
    emocon_queue_cmdf(ctx, "STEP_SNIP\t%s\t%s\t%d", et, ec, dir);
    g_free(et);
    g_free(ec);
    emocon_request_view(ctx, true);
}

static void on_sheet_paste_clean_text(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_kind[0] || !ctx->sheet_val_id) return;
    emocon_flush_pending_edit(ctx);
    bool should_close = ctx->close_on_pick;
    if (strcmp(ctx->sheet_kind, "clip") == 0) {
        char *ev = emocon_escape_tsv(ctx->sheet_val_id);
        emocon_dismiss_action_sheet(ctx);
        emocon_queue_cmdf(ctx, "CLIP_PICK\t%s\t%d\t1", ev, should_close ? 1 : 0);
        g_free(ev);
    } else if (strcmp(ctx->sheet_kind, "snippet") == 0) {
        char *ev = emocon_escape_tsv(ctx->sheet_val_id);
        emocon_dismiss_action_sheet(ctx);
        emocon_queue_cmdf(ctx, "SNIP_PICK_CLEAN\t%s\t%d", ev, should_close ? 1 : 0);
        g_free(ev);
    }
}

static void on_sheet_delete_snippet(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    emocon_flush_pending_edit(ctx);
    char *ev = emocon_escape_tsv(ctx->sheet_val_id);
    if (strcmp(ctx->sheet_kind, "clip") == 0 || strcmp(ctx->sheet_kind, "clip_img") == 0) {
        emocon_queue_cmdf(ctx, "CLIP_DEL\t%s", ev);
        g_free(ev);
        emocon_dismiss_action_sheet(ctx);
        emocon_request_view(ctx, true);
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Clipboard item deleted");
        return;
    }
    if (strcmp(ctx->sheet_kind, "snippet") == 0 || strcmp(ctx->sheet_kind, "snippet_img") == 0) {
        emocon_queue_cmdf(ctx, "DELSNIP\t%s", ev);
    } else {
        emocon_queue_cmdf(ctx, "DEL\t%s", ev);
    }
    g_free(ev);
    emocon_dismiss_action_sheet(ctx);
    emocon_request_chips(ctx, ctx->page);
    emocon_request_view(ctx, true);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Custom snippet deleted");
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
    emocon_deliver_text(ctx, txt, ctx->close_on_pick);
    g_free(txt);
    emocon_request_view(ctx, true);
}

static void on_sheet_save_tags(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->sheet_tags_entry) return;
    const char *tags = gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_tags_entry));
    char *etags = emocon_escape_tsv(tags ? tags : "");
    emocon_queue_cmdf(ctx, "TAGS\t%s\t%s", ctx->sheet_val_id ? ctx->sheet_val_id : "", etags);
    g_free(etags);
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
    char *etxt = emocon_escape_tsv(txt);
    char *etags = emocon_escape_tsv(tags ? tags : "");
    char *cmd = g_strdup_printf("ADD\t%s\t%s", etxt, etags);
    g_free(etxt);
    g_free(etags);
    if (strlen(cmd) > EMOCON_MAX_CMD_BYTES) {
        g_free(cmd);
        if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Snippet is too large to save (max 1 MB). Your draft is still here.");
        }
        return;
    }
    /* Keep sheet & draft open until Blood confirms durable persistence via SHEET_SAVED / SHEET_SAVE_ERR */
    emocon_queue_cmd(ctx, cmd);
    g_free(cmd);
}

void emocon_request_item_sheet(AppCtx *ctx, const char *kind, const char *val_id, const char *chars, const char *hover) {
    snprintf(ctx->sheet_kind, sizeof(ctx->sheet_kind), "%s", kind ? kind : "");
    g_free(ctx->sheet_val_id);
    ctx->sheet_val_id = g_strdup(val_id ? val_id : "");
    g_free(ctx->sheet_chars);
    ctx->sheet_chars = g_strdup(chars ? chars : "");
    g_free(ctx->sheet_hover);
    ctx->sheet_hover = g_strdup(hover ? hover : "");
    char *ev = emocon_escape_tsv(ctx->sheet_val_id);
    char *ec = emocon_escape_tsv(ctx->sheet_chars);
    char *eh = emocon_escape_tsv(ctx->sheet_hover);
    emocon_queue_cmdf(ctx, "INFO\t%s\t%s\t%s\t%s", ctx->sheet_kind, ev, ec, eh);
    g_free(ev);
    g_free(ec);
    g_free(eh);
}

static void on_sheet_gif_paste_file(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_val_id) return;
    emocon_queue_cmdf(ctx, "GIF_PICK\t%s\t%d\tfile", ctx->sheet_val_id, ctx->close_on_pick ? 1 : 0);
    emocon_dismiss_action_sheet(ctx);
}

static void on_sheet_gif_copy_file(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_chars || !ctx->sheet_chars[0]) return;
    emocon_gif_copy_file_to_clipboard(ctx, ctx->sheet_chars);
    emocon_dismiss_action_sheet(ctx);
    if (ctx->footer_label) {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "GIF copied to clipboard ✓");
    }
}

static void on_sheet_gif_insert_url(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_val_id) return;
    emocon_queue_cmdf(ctx, "GIF_PICK\t%s\t%d\turl", ctx->sheet_val_id, ctx->close_on_pick ? 1 : 0);
    emocon_dismiss_action_sheet(ctx);
}

static void on_sheet_gif_open(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_val_id) return;
    emocon_queue_cmdf(ctx, "GIF_OPEN\t%s", ctx->sheet_val_id);
    emocon_dismiss_action_sheet(ctx);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Opened GIF in default viewer");
}

static void on_sheet_gif_trash(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_val_id) return;
    emocon_queue_cmdf(ctx, "GIF_DEL\t%s", ctx->sheet_val_id);
    emocon_dismiss_action_sheet(ctx);
    emocon_request_chips(ctx, "gifs");
    emocon_request_view(ctx, true);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Moved GIF to Trash · Ctrl+Z to undo");
}

static void on_sheet_save_meta(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx->sheet_add_title_entry) return;
    const char *nt = gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_title_entry));
    const char *cat = ctx->sheet_add_cat_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_cat_entry)) : "";
    const char *tags = ctx->sheet_tags_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_tags_entry)) : "";
    if (!nt || !*nt) return;
    char *e_old = emocon_escape_tsv(ctx->sheet_val_id);
    char *e_nt = emocon_escape_tsv(nt);
    char *e_tags = emocon_escape_tsv(tags ? tags : "");
    if (strcmp(ctx->sheet_kind, "gif") == 0) {
        char *e_cat = emocon_escape_tsv((cat && *cat) ? cat : "Reactions");
        emocon_queue_cmdf(ctx, "GIF_RENAME\t%s\t%s\t%s\t%s", e_old, e_nt, e_cat, e_tags);
        g_free(e_cat);
        g_free(e_old);
        g_free(e_nt);
        g_free(e_tags);
        return;
    }
    if (strcmp(ctx->sheet_kind, "clip") == 0 || strcmp(ctx->sheet_kind, "clip_img") == 0) {
        const char *def_cat = (strcmp(ctx->sheet_kind, "clip_img") == 0) ? "Images" : "Saved";
        char *e_cat = emocon_escape_tsv((cat && *cat) ? cat : def_cat);
        emocon_queue_cmdf(ctx, "CLIP_SAVE_SNIP\t%s\t%s\t%s\t%s", e_old, e_nt, e_cat, e_tags);
        g_free(e_cat);
    } else {
        const char *def_cat = (strcmp(ctx->sheet_kind, "snippet_img") == 0) ? "Images" : "AI Prompts";
        char *e_cat = emocon_escape_tsv((cat && *cat) ? cat : def_cat);
        emocon_queue_cmdf(ctx, "RENAMESNIP\t%s\t%s\t%s\t%s", e_old, e_nt, e_cat, e_tags);
        g_free(e_cat);
    }
    g_free(e_old);
    g_free(e_nt);
    g_free(e_tags);
    /* Wait for SHEET_SAVED / SHEET_SAVE_ERR from Blood before dismissing sheet or claiming saved */
}

void emocon_populate_item_sheet(AppCtx *ctx, char *info_buf) {
    bool pinned = false, is_custom = false;
    char *tags_csv = NULL;
    char *cat_val = NULL;
    char *title_val = NULL;
    char *url_val = NULL;
    char *dims_val = NULL;
    char var_hex[8][64];
    char var_chars[8][64];
    int n_vars = 0;

    char *sp = NULL;
    for (char *line = strtok_r(info_buf, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
        if (strncmp(line, "PIN\t", 4) == 0) {
            pinned = (line[4] == '1');
            ctx->sheet_pinned = pinned;
        }
        else if (strncmp(line, "CUSTOM\t", 7) == 0) is_custom = (line[7] == '1');
        else if (strncmp(line, "TITLE\t", 6) == 0) {
            g_free(title_val);
            title_val = emocon_unescape_tsv(line + 6);
        }
        else if (strncmp(line, "URL\t", 4) == 0) {
            g_free(url_val);
            url_val = emocon_unescape_tsv(line + 4);
        }
        else if (strncmp(line, "DIMS\t", 5) == 0) {
            g_free(dims_val);
            dims_val = g_strdup(line + 5);
        }
        else if (strncmp(line, "CAT\t", 4) == 0) {
            g_free(cat_val);
            cat_val = emocon_unescape_tsv(line + 4);
        }
        else if (strncmp(line, "TAGS\t", 5) == 0) {
            g_free(tags_csv);
            tags_csv = emocon_unescape_tsv(line + 5);
        }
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
    ctx->sheet_gif_url_entry = NULL;

    if (strcmp(ctx->sheet_kind, "gif") == 0) {
        g_free(ctx->sheet_gif_url);
        ctx->sheet_gif_url = g_strdup(url_val ? url_val : "");

        GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        char htxt[128];
        if (dims_val && dims_val[0]) snprintf(htxt, sizeof(htxt), "GIF · %s", dims_val);
        else snprintf(htxt, sizeof(htxt), "GIF details");
        emocon_utf8_truncate(htxt, sizeof(htxt) - 1);
        GtkWidget *tlbl = gtk_label_new(htxt);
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

        GtkWidget *xbtn = emocon_make_vector_btn("emocon-sheet-close", 24, 14, emocon_draw_title_close, NULL);
        g_signal_connect(xbtn, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
        gtk_box_append(GTK_BOX(hdr), xbtn);
        gtk_box_append(GTK_BOX(ctx->sheet_card), hdr);

        GtkWidget *acts = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        GtkWidget *b_paste = gtk_button_new_with_label("Paste");
        gtk_widget_add_css_class(b_paste, "emocon-action-pill");
        gtk_widget_set_can_focus(b_paste, FALSE);
        g_signal_connect(b_paste, "clicked", G_CALLBACK(on_sheet_gif_paste_file), ctx);
        gtk_box_append(GTK_BOX(acts), b_paste);

        GtkWidget *b_copy = gtk_button_new_with_label("Copy");
        gtk_widget_add_css_class(b_copy, "emocon-action-pill");
        gtk_widget_set_can_focus(b_copy, FALSE);
        g_signal_connect(b_copy, "clicked", G_CALLBACK(on_sheet_gif_copy_file), ctx);
        gtk_box_append(GTK_BOX(acts), b_copy);

        if (url_val && url_val[0]) {
            GtkWidget *b_url = gtk_button_new_with_label("URL");
            gtk_widget_add_css_class(b_url, "emocon-action-pill");
            gtk_widget_set_can_focus(b_url, FALSE);
            g_signal_connect(b_url, "clicked", G_CALLBACK(on_sheet_gif_insert_url), ctx);
            gtk_box_append(GTK_BOX(acts), b_url);
        }

        GtkWidget *b_open = gtk_button_new_with_label("Open");
        gtk_widget_add_css_class(b_open, "emocon-action-pill");
        gtk_widget_set_can_focus(b_open, FALSE);
        g_signal_connect(b_open, "clicked", G_CALLBACK(on_sheet_gif_open), ctx);
        gtk_box_append(GTK_BOX(acts), b_open);

        GtkWidget *b_del = gtk_button_new_with_label("Trash");
        gtk_widget_add_css_class(b_del, "emocon-danger-pill");
        gtk_widget_set_can_focus(b_del, FALSE);
        g_signal_connect(b_del, "clicked", G_CALLBACK(on_sheet_gif_trash), ctx);
        gtk_box_append(GTK_BOX(acts), b_del);
        gtk_box_append(GTK_BOX(ctx->sheet_card), acts);

        GtkWidget *row1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *et = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(et), "Title");
        if (title_val && title_val[0]) gtk_editable_set_text(GTK_EDITABLE(et), title_val);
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
        gtk_editable_set_text(GTK_EDITABLE(ec), (cat_val && cat_val[0]) ? cat_val : "Reactions");
        gtk_widget_add_css_class(ec, "emocon-search");
        gtk_widget_add_css_class(ec, "emocon-tags-entry");
        gtk_widget_set_size_request(ec, 104, 30);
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
        if (tags_csv && tags_csv[0]) gtk_editable_set_text(GTK_EDITABLE(eg), tags_csv);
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

        g_free(tags_csv);
        g_free(cat_val);
        g_free(title_val);
        g_free(url_val);
        g_free(dims_val);
        gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), TRUE);
        return;
    }

    if (strcmp(ctx->sheet_kind, "snippet") == 0 || strcmp(ctx->sheet_kind, "snippet_img") == 0
        || strcmp(ctx->sheet_kind, "clip") == 0 || strcmp(ctx->sheet_kind, "clip_img") == 0) {
        bool is_clip = (strcmp(ctx->sheet_kind, "clip") == 0 || strcmp(ctx->sheet_kind, "clip_img") == 0);
        bool is_clip_img = (strcmp(ctx->sheet_kind, "clip_img") == 0);
        bool is_text_item = (strcmp(ctx->sheet_kind, "snippet") == 0 || strcmp(ctx->sheet_kind, "clip") == 0);
        GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *tlbl = gtk_label_new(is_clip_img ? "Save image as snippet" : (is_clip ? "Save as named snippet" : "Edit snippet details"));
        gtk_widget_add_css_class(tlbl, "emocon-sheet-title");
        gtk_label_set_xalign(GTK_LABEL(tlbl), 0.0f);
        gtk_widget_set_hexpand(tlbl, TRUE);
        gtk_box_append(GTK_BOX(hdr), tlbl);
        if (is_text_item) {
            GtkWidget *pbtn = gtk_button_new_with_label("Paste clean");
            gtk_widget_add_css_class(pbtn, "emocon-action-pill");
            gtk_widget_set_can_focus(pbtn, FALSE);
            gtk_widget_set_tooltip_text(pbtn, "Strip Markdown formatting and paste as clean plain text");
            g_signal_connect(pbtn, "clicked", G_CALLBACK(on_sheet_paste_clean_text), ctx);
            gtk_box_append(GTK_BOX(hdr), pbtn);
        }
        GtkWidget *xbtn = emocon_make_vector_btn("emocon-sheet-close", 24, 14, emocon_draw_title_close, NULL);
        g_signal_connect(xbtn, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
        gtk_box_append(GTK_BOX(hdr), xbtn);
        gtk_box_append(GTK_BOX(ctx->sheet_card), hdr);

        GtkWidget *row1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *et = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(et), "Title");
        if (!is_clip && ctx->sheet_val_id) gtk_editable_set_text(GTK_EDITABLE(et), ctx->sheet_val_id);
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
        gtk_editable_set_text(GTK_EDITABLE(ec), is_clip_img ? "Images" : (is_clip ? "Saved" : ((cat_val && cat_val[0]) ? cat_val : (strcmp(ctx->sheet_kind, "snippet_img") == 0 ? "Images" : "AI Prompts"))));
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
        if (!is_clip && tags_csv && tags_csv[0]) gtk_editable_set_text(GTK_EDITABLE(eg), tags_csv);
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

        if (!is_clip) {
            GtkWidget *row_ord = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
            gtk_box_set_homogeneous(GTK_BOX(row_ord), TRUE);

            GtkWidget *top_btn = gtk_button_new_with_label("⤒ Top");
            gtk_widget_add_css_class(top_btn, "emocon-settings-btn");
            gtk_widget_set_can_focus(top_btn, FALSE);
            g_signal_connect(top_btn, "clicked", G_CALLBACK(on_sheet_snip_move_top), ctx);
            gtk_box_append(GTK_BOX(row_ord), top_btn);

            GtkWidget *up_btn = gtk_button_new_with_label("↑ Up");
            gtk_widget_add_css_class(up_btn, "emocon-settings-btn");
            gtk_widget_set_can_focus(up_btn, FALSE);
            g_object_set_data(G_OBJECT(up_btn), "step_dir", GINT_TO_POINTER(-1));
            g_signal_connect(up_btn, "clicked", G_CALLBACK(on_sheet_snip_step), ctx);
            gtk_box_append(GTK_BOX(row_ord), up_btn);

            GtkWidget *dn_btn = gtk_button_new_with_label("↓ Down");
            gtk_widget_add_css_class(dn_btn, "emocon-settings-btn");
            gtk_widget_set_can_focus(dn_btn, FALSE);
            g_object_set_data(G_OBJECT(dn_btn), "step_dir", GINT_TO_POINTER(1));
            g_signal_connect(dn_btn, "clicked", G_CALLBACK(on_sheet_snip_step), ctx);
            gtk_box_append(GTK_BOX(row_ord), dn_btn);

            gtk_box_append(GTK_BOX(ctx->sheet_card), row_ord);
        }

        g_free(tags_csv);
        g_free(cat_val);
        g_free(title_val);
        g_free(url_val);
        g_free(dims_val);
        gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), TRUE);
        emocon_activate_window_for_typing(ctx, 0);
        gtk_widget_grab_focus(et);
        return;
    }

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    char tbuf[320];
    snprintf(tbuf, sizeof(tbuf), "%s  %s", ctx->sheet_chars ? ctx->sheet_chars : "", ctx->sheet_hover ? ctx->sheet_hover : "");
    emocon_utf8_truncate(tbuf, sizeof(tbuf) - 1);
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
        gtk_editable_set_text(GTK_EDITABLE(te), tags_csv ? tags_csv : "");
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

    g_free(tags_csv);
    g_free(cat_val);
    g_free(title_val);
    g_free(url_val);
    g_free(dims_val);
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
    g_signal_connect(e1, "activate", G_CALLBACK(on_sheet_add_snippet_submit), ctx);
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
    if (!title || !*title) {
        g_free(body);
        return;
    }
    if (!body || !*body) {
        g_free(body);
        gtk_widget_grab_focus(ctx->sheet_add_body_view);
        return;
    }
    char *et = emocon_escape_tsv(title);
    char *ec = emocon_escape_tsv((cat && *cat) ? cat : "AI Prompts");
    char *eg = emocon_escape_tsv(tags ? tags : "");
    char *eb = emocon_escape_tsv(body);
    char *cmd = g_strdup_printf("ADDSNIP\t%s\t%s\t%s\t%s", et, ec, eg, eb);
    g_free(et); g_free(ec); g_free(eg); g_free(eb); g_free(body);
    if (strlen(cmd) > EMOCON_MAX_CMD_BYTES) {
        g_free(cmd);
        if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Snippet is too large to save (max 1 MB). Your draft is still here.");
        }
        return;
    }
    /* Keep the snippet editor & draft open until Blood confirms durable save via SHEET_SAVED / SHEET_SAVE_ERR! */
    emocon_queue_cmd(ctx, cmd);
    g_free(cmd);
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
    g_signal_connect(et, "activate", G_CALLBACK(on_sheet_add_text_snippet_submit), ctx);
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
    g_signal_connect(ec, "activate", G_CALLBACK(on_sheet_add_text_snippet_submit), ctx);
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

static void on_sheet_choose_gif_files(GtkButton *btn, gpointer data) {
    (void)btn;
    emocon_gif_open_file_chooser((AppCtx *)data);
}

static void on_sheet_add_gif_submit(GtkWidget *w, gpointer data) {
    (void)w;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_gif_url_entry) return;
    const char *url = gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_gif_url_entry));
    if (!url || !*url) return;
    char *u_copy = g_strstrip(g_strdup(url));
    if (!u_copy[0]) {
        g_free(u_copy);
        return;
    }
    const char *title = ctx->sheet_add_title_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_title_entry)) : "";
    const char *cat = ctx->sheet_add_cat_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_cat_entry)) : "Reactions";
    const char *tags = ctx->sheet_add_tags_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_tags_entry)) : "";
    char *t_copy = g_strdup(title ? title : "");
    char *c_copy = g_strdup((cat && *cat) ? cat : "Reactions");
    char *g_copy = g_strdup(tags ? tags : "");
    emocon_dismiss_action_sheet(ctx);
    emocon_gif_download_url(ctx, u_copy, t_copy, c_copy, g_copy);
    g_free(u_copy);
    g_free(t_copy);
    g_free(c_copy);
    g_free(g_copy);
}

void emocon_open_add_gif_sheet(AppCtx *ctx) {
    emocon_clear_box(ctx->sheet_card);
    ctx->sheet_pin_btn = NULL;
    ctx->sheet_tags_entry = NULL;
    ctx->sheet_add_text_entry = NULL;
    ctx->sheet_add_body_view = NULL;

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *tlbl = gtk_label_new("Add GIF to Vault");
    gtk_widget_add_css_class(tlbl, "emocon-sheet-title");
    gtk_label_set_xalign(GTK_LABEL(tlbl), 0.0f);
    gtk_widget_set_hexpand(tlbl, TRUE);
    gtk_box_append(GTK_BOX(hdr), tlbl);

    GtkWidget *xbtn = emocon_make_vector_btn("emocon-sheet-close", 24, 14, emocon_draw_title_close, NULL);
    g_signal_connect(xbtn, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
    gtk_box_append(GTK_BOX(hdr), xbtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), hdr);

    GtkWidget *fbtn = gtk_button_new_with_label("Choose .gif file(s) from computer…");
    gtk_widget_add_css_class(fbtn, "emocon-settings-btn");
    gtk_widget_set_can_focus(fbtn, FALSE);
    g_signal_connect(fbtn, "clicked", G_CALLBACK(on_sheet_choose_gif_files), ctx);
    gtk_box_append(GTK_BOX(ctx->sheet_card), fbtn);

    GtkWidget *eu = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(eu), "Or paste a direct .gif URL (https://…)");
    gtk_widget_add_css_class(eu, "emocon-search");
    gtk_widget_add_css_class(eu, "emocon-tags-entry");
    gtk_widget_set_size_request(eu, -1, 30);
    GtkGesture *cu = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cu), GTK_PHASE_CAPTURE);
    g_signal_connect(cu, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(eu, GTK_EVENT_CONTROLLER(cu));
    g_signal_connect(eu, "activate", G_CALLBACK(on_sheet_add_gif_submit), ctx);
    ctx->sheet_gif_url_entry = eu;
    gtk_box_append(GTK_BOX(ctx->sheet_card), eu);

    GtkWidget *tip = gtk_label_new("Tip: Copy Image saves animated GIFs directly; enable .gif URL auto-download in Settings → GIFs & Clips");
    gtk_widget_add_css_class(tip, "emocon-setting-desc");
    gtk_label_set_xalign(GTK_LABEL(tip), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(tip), TRUE);
    gtk_box_append(GTK_BOX(ctx->sheet_card), tip);

    GtkWidget *row1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *et = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(et), "Title (optional)");
    gtk_widget_add_css_class(et, "emocon-search");
    gtk_widget_add_css_class(et, "emocon-tags-entry");
    gtk_widget_set_hexpand(et, TRUE);
    gtk_widget_set_size_request(et, -1, 30);
    GtkGesture *ct = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(ct), GTK_PHASE_CAPTURE);
    g_signal_connect(ct, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(et, GTK_EVENT_CONTROLLER(ct));
    g_signal_connect(et, "activate", G_CALLBACK(on_sheet_add_gif_submit), ctx);
    ctx->sheet_add_title_entry = et;
    gtk_box_append(GTK_BOX(row1), et);

    GtkWidget *ec = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(ec), "Reactions");
    gtk_entry_set_placeholder_text(GTK_ENTRY(ec), "Category");
    gtk_widget_add_css_class(ec, "emocon-search");
    gtk_widget_add_css_class(ec, "emocon-tags-entry");
    gtk_widget_set_size_request(ec, 104, 30);
    GtkGesture *cc = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cc), GTK_PHASE_CAPTURE);
    g_signal_connect(cc, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(ec, GTK_EVENT_CONTROLLER(cc));
    g_signal_connect(ec, "activate", G_CALLBACK(on_sheet_add_gif_submit), ctx);
    ctx->sheet_add_cat_entry = ec;
    gtk_box_append(GTK_BOX(row1), ec);
    gtk_box_append(GTK_BOX(ctx->sheet_card), row1);

    GtkWidget *row2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *eg = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(eg), "Tags (optional, comma-separated)");
    gtk_widget_add_css_class(eg, "emocon-search");
    gtk_widget_add_css_class(eg, "emocon-tags-entry");
    gtk_widget_set_hexpand(eg, TRUE);
    gtk_widget_set_size_request(eg, -1, 30);
    GtkGesture *cg = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cg), GTK_PHASE_CAPTURE);
    g_signal_connect(cg, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(eg, GTK_EVENT_CONTROLLER(cg));
    g_signal_connect(eg, "activate", G_CALLBACK(on_sheet_add_gif_submit), ctx);
    ctx->sheet_add_tags_entry = eg;
    gtk_box_append(GTK_BOX(row2), eg);

    GtkWidget *abtn = gtk_button_new_with_label("Save URL");
    gtk_widget_add_css_class(abtn, "emocon-action-pill");
    gtk_widget_set_can_focus(abtn, FALSE);
    g_signal_connect(abtn, "clicked", G_CALLBACK(on_sheet_add_gif_submit), ctx);
    gtk_box_append(GTK_BOX(row2), abtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), row2);

    gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), TRUE);
    emocon_activate_window_for_typing(ctx, 0);
    gtk_widget_grab_focus(eu);
}

static void online_gif_sheet_save(AppCtx *ctx, bool pin) {
    if (!ctx || !ctx->sheet_gif_url || !ctx->sheet_gif_url[0]) return;
    const char *title = ctx->sheet_add_title_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_title_entry)) : "";
    const char *cat = ctx->sheet_add_cat_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_cat_entry)) : "";
    const char *tags = ctx->sheet_add_tags_entry ? gtk_editable_get_text(GTK_EDITABLE(ctx->sheet_add_tags_entry)) : "";
    const char *use_cat = (cat && *cat) ? cat : "Reactions";
    if (pin) {
        emocon_gif_download_and_pin_url(ctx, ctx->sheet_gif_url, title ? title : "", use_cat, tags ? tags : "");
    } else {
        emocon_gif_download_url(ctx, ctx->sheet_gif_url, title ? title : "", use_cat, tags ? tags : "");
    }
    emocon_dismiss_action_sheet(ctx);
}

static void on_sheet_online_gif_save(GtkWidget *w, gpointer data) {
    (void)w;
    online_gif_sheet_save((AppCtx *)data, false);
}

static void on_sheet_online_gif_save_pin(GtkButton *btn, gpointer data) {
    (void)btn;
    online_gif_sheet_save((AppCtx *)data, true);
}

static void on_sheet_online_gif_insert_url(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_gif_url || !ctx->sheet_gif_url[0]) return;
    if (!(g_str_has_prefix(ctx->sheet_gif_url, "https://") || g_str_has_prefix(ctx->sheet_gif_url, "http://"))) {
        emocon_dismiss_action_sheet(ctx);
        return;
    }
    char *u = g_strdup(ctx->sheet_gif_url);
    emocon_dismiss_action_sheet(ctx);
    emocon_deliver_text(ctx, u, ctx->close_on_pick);
    g_free(u);
}

static void on_sheet_online_gif_copy_link(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_gif_url || !ctx->sheet_gif_url[0]) return;
    GdkDisplay *disp = gdk_display_get_default();
    GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
    if (cb) {
        emocon_gif_discard_pending_restore(ctx);
        emocon_arm_clip_suppress(ctx);
        gdk_clipboard_set_text(cb, ctx->sheet_gif_url);
        if (disp) gdk_display_flush(disp);
    }
    emocon_dismiss_action_sheet(ctx);
    if (ctx->footer_label) {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "GIF link copied ✓");
    }
}

static void on_sheet_online_gif_open_browser(GtkButton *btn, gpointer data) {
    (void)btn;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->sheet_gif_url || !ctx->sheet_gif_url[0]) return;
    if (g_str_has_prefix(ctx->sheet_gif_url, "https://") || g_str_has_prefix(ctx->sheet_gif_url, "http://")) {
        GtkUriLauncher *ul = gtk_uri_launcher_new(ctx->sheet_gif_url);
        gtk_uri_launcher_launch(ul, ctx->win ? GTK_WINDOW(ctx->win) : NULL, NULL, NULL, NULL);
        g_object_unref(ul);
        if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Opened GIF in browser");
        }
    }
    emocon_dismiss_action_sheet(ctx);
}

void emocon_open_online_gif_sheet(AppCtx *ctx, const char *title, const char *gif_url, const char *tags) {
    if (!ctx || !gif_url || !*gif_url) return;
    snprintf(ctx->sheet_kind, sizeof(ctx->sheet_kind), "gif_online");
    g_free(ctx->sheet_gif_url);
    ctx->sheet_gif_url = g_strdup(gif_url);
    emocon_clear_box(ctx->sheet_card);
    ctx->sheet_pin_btn = NULL;
    ctx->sheet_tags_entry = NULL;
    ctx->sheet_add_text_entry = NULL;
    ctx->sheet_add_tags_entry = NULL;
    ctx->sheet_add_title_entry = NULL;
    ctx->sheet_add_cat_entry = NULL;
    ctx->sheet_add_body_view = NULL;
    ctx->sheet_gif_url_entry = NULL;

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *tlbl = gtk_label_new("Online GIF");
    gtk_widget_add_css_class(tlbl, "emocon-sheet-title");
    gtk_label_set_xalign(GTK_LABEL(tlbl), 0.0f);
    gtk_widget_set_hexpand(tlbl, TRUE);
    gtk_box_append(GTK_BOX(hdr), tlbl);

    GtkWidget *pin_btn = gtk_button_new_with_label("★ Save & Pin");
    gtk_widget_add_css_class(pin_btn, "emocon-action-pill");
    gtk_widget_set_can_focus(pin_btn, FALSE);
    g_signal_connect(pin_btn, "clicked", G_CALLBACK(on_sheet_online_gif_save_pin), ctx);
    gtk_box_append(GTK_BOX(hdr), pin_btn);

    GtkWidget *xbtn = emocon_make_vector_btn("emocon-sheet-close", 24, 14, emocon_draw_title_close, NULL);
    g_signal_connect(xbtn, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
    gtk_box_append(GTK_BOX(hdr), xbtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), hdr);

    GtkWidget *acts = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *b_url = gtk_button_new_with_label("Insert URL");
    gtk_widget_add_css_class(b_url, "emocon-action-pill");
    gtk_widget_set_can_focus(b_url, FALSE);
    g_signal_connect(b_url, "clicked", G_CALLBACK(on_sheet_online_gif_insert_url), ctx);
    gtk_box_append(GTK_BOX(acts), b_url);

    GtkWidget *b_copy = gtk_button_new_with_label("Copy Link");
    gtk_widget_add_css_class(b_copy, "emocon-action-pill");
    gtk_widget_set_can_focus(b_copy, FALSE);
    g_signal_connect(b_copy, "clicked", G_CALLBACK(on_sheet_online_gif_copy_link), ctx);
    gtk_box_append(GTK_BOX(acts), b_copy);

    GtkWidget *b_open = gtk_button_new_with_label("Open");
    gtk_widget_add_css_class(b_open, "emocon-action-pill");
    gtk_widget_set_can_focus(b_open, FALSE);
    g_signal_connect(b_open, "clicked", G_CALLBACK(on_sheet_online_gif_open_browser), ctx);
    gtk_box_append(GTK_BOX(acts), b_open);
    gtk_box_append(GTK_BOX(ctx->sheet_card), acts);

    GtkWidget *row1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *et = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(et), "Title");
    if (title && title[0]) gtk_editable_set_text(GTK_EDITABLE(et), title);
    gtk_widget_add_css_class(et, "emocon-search");
    gtk_widget_add_css_class(et, "emocon-tags-entry");
    gtk_widget_set_hexpand(et, TRUE);
    gtk_widget_set_size_request(et, -1, 30);
    GtkGesture *ct = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(ct), GTK_PHASE_CAPTURE);
    g_signal_connect(ct, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(et, GTK_EVENT_CONTROLLER(ct));
    g_signal_connect(et, "activate", G_CALLBACK(on_sheet_online_gif_save), ctx);
    ctx->sheet_add_title_entry = et;
    gtk_box_append(GTK_BOX(row1), et);

    GtkWidget *ec = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(ec), "Reactions");
    gtk_entry_set_placeholder_text(GTK_ENTRY(ec), "Category");
    gtk_widget_add_css_class(ec, "emocon-search");
    gtk_widget_add_css_class(ec, "emocon-tags-entry");
    gtk_widget_set_size_request(ec, 104, 30);
    GtkGesture *cc = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cc), GTK_PHASE_CAPTURE);
    g_signal_connect(cc, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(ec, GTK_EVENT_CONTROLLER(cc));
    g_signal_connect(ec, "activate", G_CALLBACK(on_sheet_online_gif_save), ctx);
    ctx->sheet_add_cat_entry = ec;
    gtk_box_append(GTK_BOX(row1), ec);
    gtk_box_append(GTK_BOX(ctx->sheet_card), row1);

    GtkWidget *row2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *eg = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(eg), "Search tags (comma-separated)");
    char tbuf[384];
    if (tags && tags[0] && ctx->query[0]) snprintf(tbuf, sizeof(tbuf), "%s, %s, online", tags, ctx->query);
    else if (ctx->query[0]) snprintf(tbuf, sizeof(tbuf), "%s, online", ctx->query);
    else if (tags && tags[0]) snprintf(tbuf, sizeof(tbuf), "%s, online", tags);
    else snprintf(tbuf, sizeof(tbuf), "online");
    gtk_editable_set_text(GTK_EDITABLE(eg), tbuf);
    gtk_widget_add_css_class(eg, "emocon-search");
    gtk_widget_add_css_class(eg, "emocon-tags-entry");
    gtk_widget_set_hexpand(eg, TRUE);
    gtk_widget_set_size_request(eg, -1, 30);
    GtkGesture *cg = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(cg), GTK_PHASE_CAPTURE);
    g_signal_connect(cg, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(eg, GTK_EVENT_CONTROLLER(cg));
    g_signal_connect(eg, "activate", G_CALLBACK(on_sheet_online_gif_save), ctx);
    ctx->sheet_add_tags_entry = eg;
    gtk_box_append(GTK_BOX(row2), eg);

    GtkWidget *sbtn = gtk_button_new_with_label("Save");
    gtk_widget_add_css_class(sbtn, "emocon-action-pill");
    gtk_widget_set_can_focus(sbtn, FALSE);
    g_signal_connect(sbtn, "clicked", G_CALLBACK(on_sheet_online_gif_save), ctx);
    gtk_box_append(GTK_BOX(row2), sbtn);
    gtk_box_append(GTK_BOX(ctx->sheet_card), row2);

    gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), TRUE);
}
