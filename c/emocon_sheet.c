/* Docked right-click Action Sheet (one-off skin tones, custom tags, pin/unpin,
 * custom snippet add/delete) for Emocon. */
#include "emocon_internal.h"

#include <stdio.h>
#include <string.h>

static void clear_sheet(AppCtx *ctx) {
    emocon_cancel_file_dialog(ctx);
    emocon_cancel_snip_request(ctx);
    if ((ctx->sheet_is_quicklook || ctx->sheet_is_template) && ctx->search_entry
        && !ctx->in_editor && !ctx->in_settings && !ctx->in_shortcuts)
        gtk_widget_set_visible(ctx->search_entry, TRUE);
    ctx->sheet_is_quicklook = false;
    ctx->sheet_is_template = false;
    g_clear_pointer(&ctx->quicklook_kind, g_free);
    g_clear_pointer(&ctx->quicklook_val_id, g_free);
    g_clear_pointer(&ctx->quicklook_body, g_free);
    g_clear_pointer(&ctx->template_var_names, g_ptr_array_unref);
    g_clear_pointer(&ctx->template_var_entries, g_ptr_array_unref);
    ctx->sheet_pin_btn = NULL;
    ctx->sheet_tags_entry = NULL;
    ctx->sheet_add_text_entry = NULL;
    ctx->sheet_add_tags_entry = NULL;
    ctx->sheet_add_title_entry = NULL;
    ctx->sheet_add_cat_entry = NULL;
    ctx->sheet_add_body_view = NULL;
    ctx->sheet_gif_url_entry = NULL;
    if (ctx->sheet_card) emocon_clear_box(ctx->sheet_card);
}

void emocon_dismiss_action_sheet(AppCtx *ctx) {
    if (!ctx) return;
    bool open = ctx->sheet_revealer && gtk_revealer_get_reveal_child(GTK_REVEALER(ctx->sheet_revealer));
    if (open) gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), FALSE);
    clear_sheet(ctx);
    if (open && ctx->search_active && ctx->query[0] == '\0') {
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

static void attach_typing_focus(AppCtx *ctx, GtkWidget *widget) {
    GtkGesture *click = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click), GTK_PHASE_CAPTURE);
    g_signal_connect(click, "pressed", G_CALLBACK(emocon_on_entry_click_focus), ctx);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(click));
}

static GtkWidget *add_row(GtkWidget *parent, const char *style) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    if (style) gtk_widget_add_css_class(row, style);
    gtk_box_append(GTK_BOX(parent), row);
    return row;
}

static GtkWidget *add_label(GtkWidget *parent, const char *text, const char *style) {
    GtkWidget *label = gtk_label_new(text);
    gtk_widget_add_css_class(label, style);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 1);
    gtk_widget_set_hexpand(label, TRUE);
    gtk_box_append(GTK_BOX(parent), label);
    return label;
}

static GtkWidget *add_button(GtkWidget *parent, const char *text, const char *style,
                             GCallback callback, gpointer data) {
    GtkWidget *button = gtk_button_new_with_label(text);
    gtk_widget_add_css_class(button, style);
    gtk_widget_set_focus_on_click(button, FALSE);
    g_signal_connect(button, "clicked", callback, data);
    gtk_box_append(GTK_BOX(parent), button);
    return button;
}

static GtkWidget *add_entry(AppCtx *ctx, GtkWidget *parent, const char *placeholder) {
    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), placeholder);
    gtk_widget_add_css_class(entry, "emocon-search");
    gtk_widget_add_css_class(entry, "emocon-tags-entry");
    gtk_widget_set_hexpand(entry, TRUE);
    /* GTK 4.14 can measure a digit at 136 px with the emoji fallback.
     * Keep the minimum small and let the row allocate the available space. */
    gtk_editable_set_width_chars(GTK_EDITABLE(entry), 1);
    gtk_widget_set_size_request(entry, -1, 24);
    attach_typing_focus(ctx, entry);
    gtk_box_append(GTK_BOX(parent), entry);
    return entry;
}

static GtkWidget *add_scroll(GtkWidget *parent, GtkWidget *child, bool horizontal) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    /* NEVER on the horizontal axis would let a wrapped view or a template
     * row impose its minimum width on the whole panel. */
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
        horizontal ? GTK_POLICY_AUTOMATIC : GTK_POLICY_EXTERNAL,
        horizontal ? GTK_POLICY_NEVER : GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(scroll), FALSE);
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(scroll), 0);
    gtk_widget_set_hexpand(scroll, TRUE);
    gtk_widget_set_hexpand(child, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), child);
    gtk_box_append(GTK_BOX(parent), scroll);
    return scroll;
}

static void sheet_header(AppCtx *ctx, const char *title) {
    GtkWidget *row = add_row(ctx->sheet_card, NULL);
    add_label(row, title, "emocon-sheet-title");
    GtkWidget *close = emocon_make_vector_btn("emocon-sheet-close", 24, 14, emocon_draw_title_close, NULL);
    g_signal_connect(close, "clicked", G_CALLBACK(on_sheet_close_clicked), ctx);
    gtk_box_append(GTK_BOX(row), close);
}

static void reveal_sheet(AppCtx *ctx, GtkWidget *focus) {
    gtk_revealer_set_reveal_child(GTK_REVEALER(ctx->sheet_revealer), TRUE);
    if (focus) {
        emocon_activate_window_for_typing(ctx, 0);
        gtk_widget_grab_focus(focus);
    }
}

/* The entry lives alongside the scroller so rebuilding pills never destroys
 * an in-progress category draft. Hidden entries retain the selected name. */
static void fill_categories(AppCtx *ctx, GtkWidget *box, GtkWidget *entry, const char *selected);

static void select_category(AppCtx *ctx, GtkWidget *entry, const char *name) {
    GtkWidget *box = g_object_get_data(G_OBJECT(entry), "category-box");
    bool unfiled = !name || !*name || !g_ascii_strcasecmp(name, "Inbox") || !g_ascii_strcasecmp(name, "General");
    g_autofree char *selected = g_strdup(unfiled ? "General" : name);
    if (entry == ctx->editor_cat_new_entry && g_strcmp0(ctx->editor_cat, selected)) {
        g_free(ctx->editor_cat);
        ctx->editor_cat = g_strdup(selected);
        ctx->editor_dirty = true;
    }
    gtk_widget_set_visible(entry, FALSE);
    gtk_editable_set_text(GTK_EDITABLE(entry), selected);
    g_object_set_data_full(G_OBJECT(entry), "selected", g_strdup(selected), g_free);
    if (entry == ctx->editor_cat_new_entry) emocon_refresh_editor_cat_pills(ctx);
    else fill_categories(ctx, box, entry, selected);
}

static bool valid_category_entry(AppCtx *ctx, const char *name) {
    if (emocon_is_snip_category(name) && strlen(name) < sizeof(ctx->active_cat)) return true;
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Choose a non-reserved category under 128 bytes");
    return false;
}

static bool commit_category(GtkWidget *entry, AppCtx *ctx) {
    if (!entry || (entry != ctx->editor_cat_new_entry && entry != ctx->sheet_add_cat_entry)
        || !gtk_widget_get_visible(entry)) return true;
    g_autofree char *name = g_strdup(gtk_editable_get_text(GTK_EDITABLE(entry)));
    g_strstrip(name);
    if (!valid_category_entry(ctx, name)) return false;
    /* Reuse an existing pill's spelling rather than creating a hidden case variant. */
    for (guint i = 0; ctx->snips_categories && i < ctx->snips_categories->len; i++) {
        const char *cat = g_ptr_array_index(ctx->snips_categories, i);
        if (g_ascii_strcasecmp(cat, name) == 0) {
            select_category(ctx, entry, cat);
            return true;
        }
    }
    select_category(ctx, entry, name);
    return true;
}

static void category_activate(GtkEntry *entry, AppCtx *ctx) {
    if (!commit_category(GTK_WIDGET(entry), ctx)) return;
    GtkWidget *next = ctx->in_editor ? ctx->editor_tags_entry : ctx->sheet_tags_entry;
    if (next) gtk_widget_grab_focus(next);
}

static void category_clicked(GtkButton *button, AppCtx *ctx) {
    GtkWidget *entry = g_object_get_data(G_OBJECT(button), "category-entry");
    select_category(ctx, entry, g_object_get_data(G_OBJECT(button), "category-value"));
}

static void category_new(GtkButton *button, AppCtx *ctx) {
    GtkWidget *entry = g_object_get_data(G_OBJECT(button), "category-entry");
    if (!gtk_widget_get_visible(entry)) {
        gtk_editable_set_text(GTK_EDITABLE(entry), "");
        gtk_widget_set_visible(entry, TRUE);
    }
    emocon_activate_window_for_typing(ctx, 0);
    gtk_widget_grab_focus(entry);
}

/* Scroll to the selected pill once the scroller has its actual allocation.
 * The tick belongs to the pill and is dropped automatically on a rebuild. */
static gboolean reveal_category(GtkWidget *pill, GdkFrameClock *clock, gpointer data) {
    (void)clock;
    (void)data;
    GtkWidget *scroll = gtk_widget_get_ancestor(pill, GTK_TYPE_SCROLLED_WINDOW);
    if (!scroll || !gtk_widget_has_css_class(pill, "active")) return G_SOURCE_REMOVE;
    GtkAdjustment *adj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(scroll));
    double page = gtk_adjustment_get_page_size(adj);
    if (page <= 0 || !gtk_widget_get_width(pill)) return G_SOURCE_CONTINUE;
    graphene_rect_t rect;
    if (gtk_widget_compute_bounds(pill, gtk_widget_get_parent(pill), &rect))
        gtk_adjustment_clamp_page(adj, rect.origin.x, rect.origin.x + MIN(rect.size.width, page));
    return G_SOURCE_REMOVE;
}

void emocon_reveal_active_pill(GtkWidget *pill) {
    gtk_widget_add_tick_callback(pill, reveal_category, NULL, NULL);
}

static void fill_categories(AppCtx *ctx, GtkWidget *box, GtkWidget *entry, const char *selected) {
    static const char *defaults[] = {"General", "AI Prompts", "Code", "Work", "Notes"};
    GPtrArray *cats = ctx->snips_categories;
    bool use_defaults = !cats || !cats->len;
    guint count = use_defaults ? G_N_ELEMENTS(defaults) : cats->len;
    emocon_clear_box(box);
    bool found = false;
    for (guint i = 0; i <= count; i++) {
        if (i == count && found) break;
        const char *name = i == count ? selected :
            (use_defaults ? defaults[i] : g_ptr_array_index(cats, i));
        GtkWidget *pill = add_button(box, !g_ascii_strcasecmp(name, "General") ? "Inbox" : name, "emocon-cat-pill", G_CALLBACK(category_clicked), ctx);
        g_object_set_data(G_OBJECT(pill), "category-entry", entry);
        g_object_set_data_full(G_OBJECT(pill), "category-value", g_strdup(name), g_free);
        if (!g_ascii_strcasecmp(name, selected)) {
            gtk_widget_add_css_class(pill, "active");
            emocon_reveal_active_pill(pill);
            found = true;
        }
    }
}

static GtkWidget *add_categories(AppCtx *ctx, GtkWidget *parent, GtkWidget **out_box) {
    GtkWidget *row = add_row(parent, "emocon-editor-cat-row");
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    add_scroll(row, box, true);
    GtkWidget *entry = add_entry(ctx, row, "New category");
    gtk_widget_set_hexpand(entry, FALSE);
    gtk_widget_set_visible(entry, FALSE);
    g_object_set_data(G_OBJECT(entry), "category-box", box);
    GtkWidget *plus = add_button(row, "+ New", "emocon-cat-pill", G_CALLBACK(category_new), ctx);
    g_object_set_data(G_OBJECT(plus), "category-entry", entry);
    /* A leave handler can rebuild and destroy the very pill being clicked.
     * Commit on Enter or save, and leave an unfinished draft visible on blur. */
    g_signal_connect(entry, "activate", G_CALLBACK(category_activate), ctx);
    if (out_box) *out_box = box;
    return entry;
}

static void request_body(AppCtx *ctx, bool preview, bool clean) {
    bool from_preview = ctx->sheet_is_quicklook;
    emocon_request_card_body(ctx, from_preview ? ctx->quicklook_kind : ctx->sheet_kind,
                             from_preview ? ctx->quicklook_val_id : ctx->sheet_val_id, preview, clean);
}

static void edit_body(GtkButton *button, AppCtx *ctx) {
    (void)button;
    request_body(ctx, false, false);
}

static void edit_clean_body(GtkButton *button, AppCtx *ctx) {
    (void)button;
    request_body(ctx, false, true);
}

static void preview_body(GtkButton *button, AppCtx *ctx) {
    (void)button;
    request_body(ctx, true, false);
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
        g_autofree char *title = g_strdup(ctx->sheet_val_id);
        g_autofree char *body = g_strdup(ctx->sheet_chars);
        emocon_dismiss_action_sheet(ctx);
        emocon_pick_snip(ctx, title, body, should_close, true);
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
    emocon_dismiss_action_sheet(ctx);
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
    ctx->snip_read_cmd = g_queue_peek_tail(&ctx->cmd_queue);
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
    if (ctx->sheet_add_cat_entry && strcmp(ctx->sheet_kind, "gif")
        && !commit_category(ctx->sheet_add_cat_entry, ctx)) {
        gtk_widget_grab_focus(ctx->sheet_add_cat_entry);
        return;
    }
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
        const char *def_cat = (strcmp(ctx->sheet_kind, "clip_img") == 0) ? "Images" : "General";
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

    clear_sheet(ctx);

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
        sheet_header(ctx, is_clip_img ? "Save image as snippet" :
                     (is_clip ? "Save as named snippet" : "Edit snippet details"));
        GtkWidget *et = add_entry(ctx, ctx->sheet_card, "Title");
        if (!is_clip && ctx->sheet_val_id) gtk_editable_set_text(GTK_EDITABLE(et), ctx->sheet_val_id);
        g_signal_connect(et, "activate", G_CALLBACK(on_sheet_save_meta), ctx);
        ctx->sheet_add_title_entry = et;

        const char *category = is_clip_img ? "Images" : "General";
        if (!is_clip) category = cat_val && *cat_val ? cat_val :
            (!strcmp(ctx->sheet_kind, "snippet_img") ? "Images" : "AI Prompts");
        ctx->sheet_add_cat_entry = add_categories(ctx, ctx->sheet_card, NULL);
        select_category(ctx, ctx->sheet_add_cat_entry, category);

        GtkWidget *row = add_row(ctx->sheet_card, NULL);
        GtkWidget *tags = add_entry(ctx, row, "Search tags (comma-separated)");
        if (!is_clip && tags_csv) gtk_editable_set_text(GTK_EDITABLE(tags), tags_csv);
        g_signal_connect(tags, "activate", G_CALLBACK(on_sheet_save_meta), ctx);
        ctx->sheet_tags_entry = tags;
        add_button(row, "Save", "emocon-action-pill", G_CALLBACK(on_sheet_save_meta), ctx);
        if (is_text_item) {
            GtkWidget *actions = add_row(ctx->sheet_card, NULL);
            add_button(actions, is_clip ? "Open as Note" : "Edit", "emocon-action-pill", G_CALLBACK(edit_body), ctx);
            add_button(actions, is_clip ? "Clean Note" : "Quick Look", "emocon-action-pill",
                       is_clip ? G_CALLBACK(edit_clean_body) : G_CALLBACK(preview_body), ctx);
            add_button(actions, "Paste clean", "emocon-action-pill", G_CALLBACK(on_sheet_paste_clean_text), ctx);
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
    clear_sheet(ctx);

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

void emocon_refresh_editor_cat_pills(AppCtx *ctx) {
    if (!ctx || !ctx->editor_cat_box || !ctx->editor_cat) return;
    fill_categories(ctx, ctx->editor_cat_box, ctx->editor_cat_new_entry, ctx->editor_cat);
}

static void editor_changed(GtkEditable *editable, AppCtx *ctx) {
    if (GTK_WIDGET(editable) == ctx->editor_cat_new_entry && !gtk_widget_get_visible(GTK_WIDGET(editable))) return;
    ctx->editor_dirty = true;
}

static void editor_body_changed(GtkTextBuffer *buffer, AppCtx *ctx) {
    ctx->editor_dirty = true;
    int lines = gtk_text_buffer_get_line_count(buffer);
    int chars = gtk_text_buffer_get_char_count(buffer);
    char stats[80];
    g_snprintf(stats, sizeof(stats), "%d %s · %d %s",
               lines, lines == 1 ? "line" : "lines", chars, chars == 1 ? "char" : "chars");
    gtk_label_set_text(GTK_LABEL(ctx->editor_stats_lbl), stats);
}

static void editor_keep(GtkButton *button, AppCtx *ctx) {
    (void)button;
    ctx->editor_confirm_discard = false;
    gtk_widget_set_visible(ctx->editor_discard_bar, FALSE);
    gtk_widget_set_visible(gtk_widget_get_parent(ctx->editor_back_btn), TRUE);
}

static void editor_back(GtkButton *button, AppCtx *ctx) {
    (void)button;
    emocon_close_snip_editor(ctx, false);
}

static void editor_discard(GtkButton *button, AppCtx *ctx) {
    (void)button;
    emocon_close_snip_editor(ctx, true);
}

static void editor_monospace(GtkButton *button, AppCtx *ctx) {
    ctx->editor_mono = !ctx->editor_mono;
    if (ctx->editor_mono) {
        gtk_widget_add_css_class(ctx->editor_body_view, "mono");
        gtk_widget_add_css_class(GTK_WIDGET(button), "active");
    } else {
        gtk_widget_remove_css_class(ctx->editor_body_view, "mono");
        gtk_widget_remove_css_class(GTK_WIDGET(button), "active");
    }
}

void emocon_on_editor_error(AppCtx *ctx, const char *msg) {
    if (!ctx) return;
    if (ctx->editor_box) gtk_widget_set_sensitive(ctx->editor_box, TRUE);
    if (ctx->footer_label) gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg ? msg : "Could not save snippet");
}

static void editor_submit(GtkButton *button, AppCtx *ctx) {
    (void)button;
    if (!ctx->in_editor || !gtk_widget_get_sensitive(ctx->editor_box)) return;
    if (!commit_category(ctx->editor_cat_new_entry, ctx)) {
        gtk_widget_grab_focus(ctx->editor_cat_new_entry);
        return;
    }
    g_autofree char *title = g_strdup(gtk_editable_get_text(GTK_EDITABLE(ctx->editor_title_entry)));
    if (!*g_strstrip(title)) {
        emocon_on_editor_error(ctx, "Enter a title");
        gtk_widget_grab_focus(ctx->editor_title_entry);
        return;
    }
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(ctx->editor_body_view));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    g_autofree char *body = gtk_text_buffer_get_text(buffer, &start, &end, TRUE);
    if (!body[strspn(body, " \t\r\n")]) {
        emocon_on_editor_error(ctx, "Enter some text");
        gtk_widget_grab_focus(ctx->editor_body_view);
        return;
    }
    g_autofree char *old = emocon_escape_tsv(ctx->editor_orig_title);
    g_autofree char *name = emocon_escape_tsv(title);
    g_autofree char *cat = emocon_escape_tsv(ctx->editor_cat);
    g_autofree char *tags = emocon_escape_tsv(gtk_editable_get_text(GTK_EDITABLE(ctx->editor_tags_entry)));
    g_autofree char *text = emocon_escape_tsv(body);
    g_autofree char *cmd = g_strdup_printf("SNIP_SAVE_INLINE\t%s\t%s\t%s\t%s\t%s", old, name, cat, tags, text);
    if (strlen(cmd) > EMOCON_MAX_CMD_BYTES) {
        emocon_on_editor_error(ctx, "Snippet is too large to save (max 1 MB). Your draft is still here.");
        return;
    }
    /* Acknowledge exactly this draft before accepting further changes. */
    gtk_widget_set_sensitive(ctx->editor_box, FALSE);
    emocon_queue_cmd(ctx, cmd);
}

static void build_editor(AppCtx *ctx) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    ctx->editor_box = box;
    gtk_widget_add_css_class(box, "emocon-editor-root");
    GtkWidget *header = add_row(box, "emocon-editor-hdr");
    ctx->editor_back_btn = emocon_make_vector_btn("emocon-sheet-close", 26, 16, emocon_draw_back_arrow, NULL);
    gtk_widget_set_tooltip_text(ctx->editor_back_btn, "Back");
    g_signal_connect(ctx->editor_back_btn, "clicked", G_CALLBACK(editor_back), ctx);
    gtk_box_append(GTK_BOX(header), ctx->editor_back_btn);
    ctx->editor_title_lbl = add_label(header, "", "emocon-editor-title");
    ctx->editor_mono_btn = add_button(header, "Monospace", "emocon-cat-pill", G_CALLBACK(editor_monospace), ctx);
    ctx->editor_save_btn = add_button(header, "Save", "emocon-action-pill", G_CALLBACK(editor_submit), ctx);

    GtkWidget *bar = add_row(box, "emocon-editor-discard-bar");
    ctx->editor_discard_bar = bar;
    add_label(bar, "Unsaved changes", "emocon-editor-stats");
    add_button(bar, "Discard", "emocon-danger-pill", G_CALLBACK(editor_discard), ctx);
    add_button(bar, "Keep", "emocon-action-pill", G_CALLBACK(editor_keep), ctx);
    gtk_widget_set_visible(bar, FALSE);

    ctx->editor_title_entry = add_entry(ctx, box, "Title (e.g. Meeting Notes, Code Review)");
    ctx->editor_cat_new_entry = add_categories(ctx, box, &ctx->editor_cat_box);
    ctx->editor_tags_entry = add_entry(ctx, box, "Tags (comma-separated, optional)");
    g_signal_connect(ctx->editor_title_entry, "changed", G_CALLBACK(editor_changed), ctx);
    g_signal_connect(ctx->editor_tags_entry, "changed", G_CALLBACK(editor_changed), ctx);
    g_signal_connect(ctx->editor_cat_new_entry, "changed", G_CALLBACK(editor_changed), ctx);

    GtkWidget *view = gtk_text_view_new();
    ctx->editor_body_view = view;
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(view, "emocon-editor-textview");
    gtk_widget_set_vexpand(view, TRUE);
    attach_typing_focus(ctx, view);
    GtkWidget *scroll = add_scroll(box, view, false);
    gtk_widget_add_css_class(scroll, "emocon-editor-textwrap");
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *footer = add_row(box, "emocon-editor-footer");
    ctx->editor_stats_lbl = add_label(footer, "1 line · 0 chars", "emocon-editor-stats");
    g_signal_connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), "changed", G_CALLBACK(editor_body_changed), ctx);
    gtk_stack_add_named(GTK_STACK(ctx->stack), box, "editor");
}

void emocon_open_snip_editor(AppCtx *ctx, const char *orig_title, const char *title,
                             const char *cat, const char *tags, const char *body) {
    if (!ctx || !ctx->stack || ctx->in_editor) return;
    if (!ctx->editor_box) build_editor(ctx);
    bool editing = orig_title && *orig_title;
    gtk_widget_set_sensitive(ctx->editor_box, TRUE);
    g_free(ctx->editor_orig_title);
    ctx->editor_orig_title = g_strdup(editing ? orig_title : "");
    gtk_label_set_text(GTK_LABEL(ctx->editor_title_lbl), editing ? "Edit Note / Snip" : "New Note / Snip");
    gtk_editable_set_text(GTK_EDITABLE(ctx->editor_title_entry), title ? title : "");
    select_category(ctx, ctx->editor_cat_new_entry, cat && *cat ? cat : "General");
    gtk_editable_set_text(GTK_EDITABLE(ctx->editor_tags_entry), tags ? tags : "");
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(ctx->editor_body_view));
    gtk_text_buffer_set_text(buffer, body ? body : "", -1);
    GtkTextIter start;
    gtk_text_buffer_get_start_iter(buffer, &start);
    gtk_text_buffer_place_cursor(buffer, &start);
    emocon_dismiss_action_sheet(ctx);
    ctx->in_settings = ctx->in_shortcuts = false;
    ctx->editor_initial_title = g_strdup(gtk_editable_get_text(GTK_EDITABLE(ctx->editor_title_entry)));
    ctx->editor_initial_tags = g_strdup(gtk_editable_get_text(GTK_EDITABLE(ctx->editor_tags_entry)));
    ctx->editor_initial_cat = g_strdup(ctx->editor_cat);
    ctx->editor_initial_body = g_strdup(body ? body : "");
    ctx->in_editor = true;
    gtk_widget_set_sensitive(ctx->chip_bar, FALSE);
    gtk_widget_set_visible(ctx->search_entry, FALSE);
    ctx->editor_dirty = false;
    editor_keep(NULL, ctx);
    gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), "editor");
    emocon_activate_window_for_typing(ctx, 0);
    gtk_widget_grab_focus(editing ? ctx->editor_body_view : ctx->editor_title_entry);
}

const char *emocon_new_snip_category(AppCtx *ctx) {
    const char *cat = ctx->active_cat;
    if (strcmp(ctx->page, "snippets")) return "Notes";
    if (!*cat || !g_ascii_strcasecmp(cat, "Inbox")) return "General";
    return emocon_is_snip_category(cat) ? cat : "Notes";
}

void emocon_open_add_text_snippet_sheet(AppCtx *ctx) {
    emocon_open_snip_editor(ctx, NULL, "", emocon_new_snip_category(ctx), "", "");
}

void emocon_close_snip_editor(AppCtx *ctx, bool force) {
    if (!ctx || !ctx->in_editor) return;
    if (!force && !gtk_widget_get_sensitive(ctx->editor_box)) return;
    if (!force && ctx->editor_dirty) {
        /* Compare on exit instead of copying a potentially large note per keystroke. */
        GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(ctx->editor_body_view));
        GtkTextIter start, end;
        gtk_text_buffer_get_bounds(buffer, &start, &end);
        g_autofree char *body = gtk_text_buffer_get_text(buffer, &start, &end, TRUE);
        ctx->editor_dirty = g_strcmp0(ctx->editor_initial_body, body)
            || g_strcmp0(ctx->editor_initial_title, gtk_editable_get_text(GTK_EDITABLE(ctx->editor_title_entry)))
            || g_strcmp0(ctx->editor_initial_tags, gtk_editable_get_text(GTK_EDITABLE(ctx->editor_tags_entry)))
            || g_strcmp0(ctx->editor_initial_cat, ctx->editor_cat)
            || (gtk_widget_get_visible(ctx->editor_cat_new_entry)
                && *gtk_editable_get_text(GTK_EDITABLE(ctx->editor_cat_new_entry)));
    }
    if (!force && ctx->editor_dirty) {
        /* Replace the header in place. An extra row permanently grows the
         * toplevel even after dismissing the confirmation. */
        gtk_widget_set_visible(gtk_widget_get_parent(ctx->editor_back_btn), FALSE);
        gtk_widget_set_visible(ctx->editor_discard_bar, TRUE);
        ctx->editor_confirm_discard = true;
        return;
    }
    editor_keep(NULL, ctx);
    gtk_widget_set_visible(ctx->editor_cat_new_entry, FALSE);
    gtk_editable_set_text(GTK_EDITABLE(ctx->editor_cat_new_entry), "");
    ctx->in_editor = false;
    gtk_widget_set_sensitive(ctx->chip_bar, TRUE);
    gtk_widget_set_visible(ctx->search_entry, TRUE);
    g_clear_pointer(&ctx->editor_initial_title, g_free);
    g_clear_pointer(&ctx->editor_initial_tags, g_free);
    g_clear_pointer(&ctx->editor_initial_cat, g_free);
    g_clear_pointer(&ctx->editor_initial_body, g_free);
    gtk_editable_set_text(GTK_EDITABLE(ctx->editor_title_entry), "");
    gtk_editable_set_text(GTK_EDITABLE(ctx->editor_tags_entry), "");
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(ctx->editor_body_view)), "", 0);
    ctx->editor_dirty = false;
    GtkStack *stack = GTK_STACK(ctx->stack);
    gtk_stack_set_visible_child_name(stack, gtk_stack_get_child_by_name(stack, "picker") ? "picker" : "main");
    gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
    if (!ctx->query[0]) {
        ctx->search_active = false;
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
    }
}

bool emocon_editor_handle_key(AppCtx *ctx, guint keyval, GdkModifierType state) {
    if (!ctx || !ctx->in_editor) return false;
    if ((state & GDK_CONTROL_MASK) && (keyval == GDK_KEY_s || keyval == GDK_KEY_S)) {
        editor_submit(NULL, ctx);
        return true;
    }
    if (keyval == GDK_KEY_Escape) {
        if (ctx->editor_confirm_discard) editor_keep(NULL, ctx);
        else emocon_close_snip_editor(ctx, false);
        return true;
    }
    return false;
}

void emocon_on_editor_saved(AppCtx *ctx, const char *final_title, const char *cat) {
    if (!ctx || !ctx->in_editor) return;
    ctx->editor_dirty = false;
    emocon_close_snip_editor(ctx, true);
    g_free(ctx->pending_select_val_id);
    ctx->pending_select_val_id = g_strdup(final_title);
    if (cat && !g_ascii_strcasecmp(cat, "General")) cat = "Inbox";
    if (cat && *cat && !strcmp(ctx->page, "snippets") && strcmp(ctx->active_cat, "All") &&
        strcmp(ctx->active_cat, cat)) {
        g_strlcpy(ctx->active_cat, strlen(cat) < sizeof(ctx->active_cat) ? cat : "Inbox", sizeof(ctx->active_cat));
        emocon_remember_snips_tab(ctx, ctx->active_cat);
    }
    g_autofree char *message = g_strdup_printf("Saved “%s” ✓", final_title);
    gtk_label_set_text(GTK_LABEL(ctx->footer_label), message);
    emocon_request_chips(ctx, ctx->page);
    emocon_request_view(ctx, true);
}

static void preview_paste(GtkButton *button, AppCtx *ctx) {
    bool clean = g_object_get_data(G_OBJECT(button), "clean") != NULL;
    if (!ctx->sheet_is_quicklook || !ctx->quicklook_val_id) return;
    bool snippet = g_strcmp0(ctx->quicklook_kind, "snippet") == 0;
    g_autofree char *id = g_steal_pointer(&ctx->quicklook_val_id);
    g_autofree char *body = g_steal_pointer(&ctx->quicklook_body);
    emocon_dismiss_action_sheet(ctx);
    if (snippet) {
        emocon_pick_snip(ctx, id, body, ctx->close_on_pick, clean);
    } else {
        g_autofree char *escaped = emocon_escape_tsv(id);
        emocon_queue_cmdf(ctx, "CLIP_PICK\t%s\t%d\t%d", escaped, ctx->close_on_pick, clean);
    }
}

static void preview_restore(GtkButton *button, AppCtx *ctx) {
    (void)button;
    g_autofree char *id = emocon_escape_tsv(ctx->quicklook_val_id);
    emocon_queue_cmdf(ctx, "ARCHIVE_RESTORE\t%s", id);
    emocon_dismiss_action_sheet(ctx);
}

void emocon_open_quicklook_sheet(AppCtx *ctx, const char *kind, const char *val_id,
                                 const char *title, const char *body_or_path, bool is_image) {
    if (!ctx || !kind || !val_id || !body_or_path) return;
    char *saved_kind = g_strdup(kind);
    char *saved_id = g_strdup(val_id);
    char *saved_body = g_strdup(body_or_path);
    g_autofree char *heading = g_strdup(title && *title ? title : (is_image ? "Image" : "Quick Look"));
    clear_sheet(ctx);
    gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
    ctx->sheet_is_quicklook = true;
    gtk_widget_set_visible(ctx->search_entry, FALSE);
    ctx->quicklook_kind = saved_kind;
    ctx->quicklook_val_id = saved_id;
    ctx->quicklook_body = saved_body;
    kind = saved_kind;
    body_or_path = saved_body;
    sheet_header(ctx, heading);
    if (is_image) {
        GtkWidget *picture = gtk_picture_new_for_filename(body_or_path);
        gtk_picture_set_can_shrink(GTK_PICTURE(picture), TRUE);
        gtk_widget_add_css_class(picture, "emocon-quicklook-img");
        GtkWidget *frame = gtk_scrolled_window_new();
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(frame), GTK_POLICY_EXTERNAL, GTK_POLICY_EXTERNAL);
        gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(frame), 120);
        gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(frame), TRUE);
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(frame), picture);
        gtk_box_append(GTK_BOX(ctx->sheet_card), frame);
    } else {
        GtkWidget *view = gtk_text_view_new();
        gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
        gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
        gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), body_or_path, -1);
        gtk_widget_add_css_class(view, "emocon-quicklook-body");
        attach_typing_focus(ctx, view);
        GtkWidget *scroll = add_scroll(ctx->sheet_card, view, false);
        gtk_widget_add_css_class(scroll, "emocon-quicklook-scroll");
        gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), !strcmp(kind, "snippet") ? 110 : 76);

        GtkWidget *row = add_row(ctx->sheet_card, NULL);
        add_button(row, "Paste", "emocon-action-pill", G_CALLBACK(preview_paste), ctx);
        GtkWidget *clean = add_button(row, "Paste clean", "emocon-action-pill", G_CALLBACK(preview_paste), ctx);
        g_object_set_data(G_OBJECT(clean), "clean", GINT_TO_POINTER(1));
        if (!strcmp(kind, "snippet"))
            add_button(row, "Edit", "emocon-action-pill", G_CALLBACK(edit_body), ctx);
    }
    bool archived = !strcmp(kind, "archive_clip") || !strcmp(kind, "archive_clip_img");
    if (archived || !strcmp(kind, "clip")) {
        GtkWidget *row = add_row(ctx->sheet_card, NULL);
        if (archived) add_button(row, "Restore", "emocon-action-pill", G_CALLBACK(preview_restore), ctx);
        if (!is_image) add_button(row, "Open as Note", "emocon-action-pill", G_CALLBACK(edit_body), ctx);
        if (!archived && !is_image)
            add_button(row, "Clean Note", "emocon-action-pill", G_CALLBACK(edit_clean_body), ctx);
    }
    reveal_sheet(ctx, NULL);
}

static void template_insert(GtkButton *button, AppCtx *ctx) {
    (void)button;
    if (!ctx->sheet_is_template) return;
    GString *fields = g_string_new(NULL);
    for (guint i = 0; i < ctx->template_var_names->len; i++) {
        const char *name = g_ptr_array_index(ctx->template_var_names, i);
        GtkEditable *entry = g_ptr_array_index(ctx->template_var_entries, i);
        g_autofree char *pair = g_strdup_printf("%s=%s", name, gtk_editable_get_text(entry));
        g_autofree char *escaped = emocon_escape_tsv(pair);
        if (i) g_string_append_c(fields, '\t');
        g_string_append(fields, escaped);
    }
    g_autofree char *title = g_steal_pointer(&ctx->template_pending_title);
    bool needs_clip = ctx->template_pending_needs_clip;
    bool close = ctx->template_pending_should_close;
    bool clean = ctx->template_pending_strip_md;
    emocon_dismiss_action_sheet(ctx);
    emocon_request_snip_expand_and_deliver(ctx, title, needs_clip, fields->str, close, clean);
    g_string_free(fields, TRUE);
}

static void template_next(GtkEntry *entry, AppCtx *ctx) {
    guint index;
    if (!g_ptr_array_find(ctx->template_var_entries, entry, &index)) return;
    if (index + 1 < ctx->template_var_entries->len)
        gtk_widget_grab_focus(g_ptr_array_index(ctx->template_var_entries, index + 1));
    else template_insert(NULL, ctx);
}

void emocon_open_template_sheet(AppCtx *ctx, const char *title, bool needs_clip,
                                char **var_names, int n_vars, bool should_close, bool strip_md) {
    if (!ctx || !title) return;
    clear_sheet(ctx);
    ctx->sheet_is_template = true;
    gtk_widget_set_visible(ctx->search_entry, FALSE);
    ctx->template_pending_title = g_strdup(title);
    ctx->template_pending_should_close = should_close;
    ctx->template_pending_strip_md = strip_md;
    ctx->template_pending_needs_clip = needs_clip;
    ctx->template_var_names = g_ptr_array_new_with_free_func(g_free);
    ctx->template_var_entries = g_ptr_array_new();
    g_autofree char *heading = g_strdup_printf("Fill template · %s", title);
    sheet_header(ctx, heading);
    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *scroll = add_scroll(ctx->sheet_card, list, false);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 110);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    g_autoptr(GtkSizeGroup) labels = gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
    for (int i = 0; i < n_vars; i++) {
        GtkWidget *row = add_row(list, "emocon-template-row");
        GtkWidget *label = add_label(row, var_names[i], "emocon-template-lbl");
        gtk_size_group_add_widget(labels, label);
        gtk_widget_set_tooltip_text(label, var_names[i]);
        /* Repeating the name as placeholder text also requests its full
         * width on GTK 4.14, even with max-width-chars set. */
        GtkWidget *entry = add_entry(ctx, row, NULL);
        gtk_editable_set_max_width_chars(GTK_EDITABLE(entry), 1);
        gtk_label_set_mnemonic_widget(GTK_LABEL(label), entry);
        g_ptr_array_add(ctx->template_var_names, g_strdup(var_names[i]));
        g_ptr_array_add(ctx->template_var_entries, entry);
        g_signal_connect(entry, "activate", G_CALLBACK(template_next), ctx);
    }
    GtkWidget *insert = add_button(ctx->sheet_card, "Insert", "emocon-action-pill", G_CALLBACK(template_insert), ctx);
    reveal_sheet(ctx, n_vars > 0 ? g_ptr_array_index(ctx->template_var_entries, 0) : insert);
}

static void category_submit(GtkWidget *widget, AppCtx *ctx) {
    (void)widget;
    GtkWidget *entry = ctx->sheet_add_cat_entry;
    const char *existing = g_object_get_data(G_OBJECT(entry), "existing-category");
    g_autofree char *name = g_strdup(gtk_editable_get_text(GTK_EDITABLE(entry)));
    if (!valid_category_entry(ctx, g_strstrip(name))) {
        gtk_widget_grab_focus(entry);
        return;
    }
    g_autofree char *escaped = emocon_escape_tsv(name);
    if (existing) {
        g_autofree char *old = emocon_escape_tsv(existing);
        emocon_queue_cmdf(ctx, "SNIP_CAT_RENAME\t%s\t%s", old, escaped);
    } else {
        emocon_queue_cmdf(ctx, "SNIP_CAT_ADD\t%s", escaped);
    }
}

static void category_delete(GtkButton *button, AppCtx *ctx) {
    (void)button;
    const char *existing = g_object_get_data(G_OBJECT(ctx->sheet_add_cat_entry), "existing-category");
    g_autofree char *old = emocon_escape_tsv(existing);
    emocon_queue_cmdf(ctx, "SNIP_CAT_DELETE\t%s", old);
}

void emocon_open_cat_manage_sheet(AppCtx *ctx, const char *existing_cat) {
    if (!ctx) return;
    clear_sheet(ctx);
    bool editing = existing_cat && *existing_cat;
    g_autofree char *heading = editing ? g_strdup_printf("Manage tab · %s", existing_cat) : g_strdup("New Snips tab");
    sheet_header(ctx, heading);
    GtkWidget *row = add_row(ctx->sheet_card, NULL);
    GtkWidget *entry = add_entry(ctx, row, "Tab name (e.g. SQL, Email)");
    ctx->sheet_add_cat_entry = entry;
    g_signal_connect(entry, "activate", G_CALLBACK(category_submit), ctx);
    add_button(row, editing ? "Rename" : "Create", "emocon-action-pill", G_CALLBACK(category_submit), ctx);
    if (editing) {
        gtk_editable_set_text(GTK_EDITABLE(entry), existing_cat);
        g_object_set_data_full(G_OBJECT(entry), "existing-category", g_strdup(existing_cat), g_free);
        GtkWidget *del = add_button(row, "Delete tab", "emocon-danger-pill", G_CALLBACK(category_delete), ctx);
        gtk_widget_set_tooltip_text(del, "Moves snippets to Inbox — nothing is lost");
    }
    reveal_sheet(ctx, entry);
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
    clear_sheet(ctx);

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
    clear_sheet(ctx);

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
