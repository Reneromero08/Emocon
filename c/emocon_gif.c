/* Animated GIF engine for Emocon:
 * - Lazy-loading EmoconGifPaintable (GdkPaintable wrapping GdkPixbufAnimationIter:
 *   loads animations only when entering viewport and releases animation + texture
 *   completely when offscreen or hidden -> 0% idle CPU & minimal RAM)
 * - Bounded 64 KB chunked async stream copier (hard byte cap for HTTP & clipboard)
 * - GdkContentProvider union (GFile text/uri-list + raw image/gif bytes) paste with
 *   race-safe previous-clipboard snapshot & restore
 * - Zero-clipboard Drag-and-Drop (out to apps, in from file manager)
 * - Async libsoup-3.0 streaming URL downloader & optional KLIPY/GIPHY online search */
#include "emocon_internal.h"

#include <glib/gstdio.h>
#include <inttypes.h>
#include <libsoup/soup.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
static unsigned long emocon_current_pid(void) { return (unsigned long)_getpid(); }
#else
#include <unistd.h>
static unsigned long emocon_current_pid(void) { return (unsigned long)getpid(); }
#endif

#define EMOCON_MAX_GIF_DL_BYTES (25U * 1024U * 1024U)
#define EMOCON_MAX_META_DL_BYTES (4U * 1024U * 1024U)
#define EMOCON_STREAM_CHUNK_BYTES (64U * 1024U)

/* ---- Shared Bounded Async Stream-to-File Copier (Zero Unbounded RAM/Disk) ---- */

typedef struct {
    GInputStream *in_stream;
    FILE *fp;
    char *dst_path;
    gsize max_bytes;
    gsize written;
    GCancellable *cancellable;
    EmoconBoundedCopyDone cb;
    gpointer user_data;
    uint8_t buf[EMOCON_STREAM_CHUNK_BYTES];
} BoundedCopyJob;

static void bounded_copy_finish(BoundedCopyJob *j, bool ok, bool oversize) {
    if (j->fp) {
        if (fclose(j->fp) != 0) ok = false;
        j->fp = NULL;
    }
    if (!ok && j->dst_path) {
        g_unlink(j->dst_path);
    }
    g_input_stream_close(j->in_stream, NULL, NULL);
    g_object_unref(j->in_stream);
    if (j->cancellable) g_object_unref(j->cancellable);
    g_free(j->dst_path);
    EmoconBoundedCopyDone cb = j->cb;
    gpointer ud = j->user_data;
    gsize wr = j->written;
    g_free(j);
    if (cb) cb(ok, oversize, wr, ud);
}

static void on_bounded_chunk_read(GObject *src, GAsyncResult *res, gpointer data) {
    BoundedCopyJob *j = (BoundedCopyJob *)data;
    GError *err = NULL;
    gssize n = g_input_stream_read_finish(G_INPUT_STREAM(src), res, &err);
    if (err) {
        g_error_free(err);
        bounded_copy_finish(j, false, false);
        return;
    }
    if (n == 0) {
        bounded_copy_finish(j, true, false);
        return;
    }
    if (n < 0) {
        bounded_copy_finish(j, false, false);
        return;
    }
    if (j->written + (gsize)n > j->max_bytes) {
        bounded_copy_finish(j, false, true);
        return;
    }
    if (fwrite(j->buf, 1, (size_t)n, j->fp) != (size_t)n) {
        bounded_copy_finish(j, false, false);
        return;
    }
    j->written += (gsize)n;
    g_input_stream_read_async(
        j->in_stream, j->buf, sizeof(j->buf), G_PRIORITY_DEFAULT,
        j->cancellable, on_bounded_chunk_read, j);
}

void emocon_stream_copy_bounded_async(
    GInputStream *in_stream,
    const char *dst_path,
    gsize max_bytes,
    GCancellable *cancellable,
    EmoconBoundedCopyDone cb,
    gpointer user_data)
{
    if (!in_stream || !dst_path || !*dst_path || max_bytes == 0) {
        if (cb) cb(false, false, 0, user_data);
        return;
    }
    FILE *fp = g_fopen(dst_path, "wb");
    if (!fp) {
        if (cb) cb(false, false, 0, user_data);
        return;
    }
    BoundedCopyJob *j = g_new0(BoundedCopyJob, 1);
    j->in_stream = g_object_ref(in_stream);
    j->fp = fp;
    j->dst_path = g_strdup(dst_path);
    j->max_bytes = max_bytes;
    j->cancellable = cancellable ? g_object_ref(cancellable) : NULL;
    j->cb = cb;
    j->user_data = user_data;
    g_input_stream_read_async(
        j->in_stream, j->buf, sizeof(j->buf), G_PRIORITY_DEFAULT,
        j->cancellable, on_bounded_chunk_read, j);
}

/* ---- Lazy-Loading Lightweight GdkPaintable for Animated GIFs ---- */

#define EMOCON_TYPE_GIF_PAINTABLE (emocon_gif_paintable_get_type())
G_DECLARE_FINAL_TYPE(EmoconGifPaintable, emocon_gif_paintable, EMOCON, GIF_PAINTABLE, GObject)

struct _EmoconGifPaintable {
    GObject parent_instance;
    char *path;
    GdkPixbufAnimation *anim;
    GdkPixbufAnimationIter *iter;
    GdkTexture *cur_tex;
    guint timer_id;
    int nat_w;
    int nat_h;
    int early_retries;
    bool playing;
    bool load_failed;
};

static void gif_paintable_iface_init(GdkPaintableInterface *iface);

G_DEFINE_TYPE_WITH_CODE(
    EmoconGifPaintable, emocon_gif_paintable, G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(GDK_TYPE_PAINTABLE, gif_paintable_iface_init))

static void gif_paintable_refresh_texture(EmoconGifPaintable *self) {
    if (!self || !self->iter) return;
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    GdkPixbuf *pb = gdk_pixbuf_animation_iter_get_pixbuf(self->iter);
    if (pb) {
        GdkTexture *nt = gdk_texture_new_for_pixbuf(pb);
        g_clear_object(&self->cur_tex);
        self->cur_tex = nt;
    }
    G_GNUC_END_IGNORE_DEPRECATIONS
}

static bool gif_paintable_ensure_loaded(EmoconGifPaintable *self) {
    if (!self) return false;
    if (self->anim && self->iter) {
        if (!self->cur_tex) gif_paintable_refresh_texture(self);
        return true;
    }
    if (self->load_failed || !self->path || !*self->path) return false;
    GError *err = NULL;
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    GdkPixbufAnimation *anim = gdk_pixbuf_animation_new_from_file(self->path, &err);
    G_GNUC_END_IGNORE_DEPRECATIONS
    if (err) g_error_free(err);
    if (!anim) {
        self->load_failed = true;
        return false;
    }
    self->anim = anim;
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    int aw = gdk_pixbuf_animation_get_width(anim);
    int ah = gdk_pixbuf_animation_get_height(anim);
    if (aw > 0) self->nat_w = aw;
    if (ah > 0) self->nat_h = ah;
    self->iter = gdk_pixbuf_animation_get_iter(anim, NULL);
    G_GNUC_END_IGNORE_DEPRECATIONS
    gif_paintable_refresh_texture(self);
    gdk_paintable_invalidate_contents(GDK_PAINTABLE(self));
    return true;
}

static void gif_paintable_unload(EmoconGifPaintable *self) {
    if (!self) return;
    self->playing = false;
    self->early_retries = 0;
    if (self->timer_id) {
        g_source_remove(self->timer_id);
        self->timer_id = 0;
    }
    g_clear_object(&self->cur_tex);
    g_clear_object(&self->iter);
    g_clear_object(&self->anim);
}

static gboolean gif_paintable_tick(gpointer data);

static void gif_paintable_schedule(EmoconGifPaintable *self) {
    if (!self || !self->playing || !self->iter || !self->anim) return;
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    if (gdk_pixbuf_animation_is_static_image(self->anim)) return;
    int delay = gdk_pixbuf_animation_iter_get_delay_time(self->iter);
    G_GNUC_END_IGNORE_DEPRECATIONS
    if (delay < 0) return;
    if (delay < 20) delay = 100;
    if (delay > 5000) delay = 5000;
    /* Add 2ms slack so g_timeout_add does not wake micro-seconds before gdk-pixbuf's frame deadline */
    self->timer_id = g_timeout_add((guint)delay + 2, gif_paintable_tick, self);
}

static gboolean gif_paintable_tick(gpointer data) {
    EmoconGifPaintable *self = EMOCON_GIF_PAINTABLE(data);
    self->timer_id = 0;
    if (!self->playing || !self->iter) return G_SOURCE_REMOVE;
    bool advanced = false;
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    if (gdk_pixbuf_animation_iter_advance(self->iter, NULL)) {
        advanced = true;
        gif_paintable_refresh_texture(self);
        gdk_paintable_invalidate_contents(GDK_PAINTABLE(self));
    }
    G_GNUC_END_IGNORE_DEPRECATIONS
    if (advanced) {
        self->early_retries = 0;
        gif_paintable_schedule(self);
    } else if (self->anim) {
        /* Woke slightly before gdk-pixbuf's frame deadline; retry shortly instead of doubling frame duration */
        G_GNUC_BEGIN_IGNORE_DEPRECATIONS
        bool is_static = gdk_pixbuf_animation_is_static_image(self->anim);
        int delay = gdk_pixbuf_animation_iter_get_delay_time(self->iter);
        G_GNUC_END_IGNORE_DEPRECATIONS
        if (!is_static && delay >= 0) {
            if (self->early_retries < 8) {
                self->early_retries++;
                self->timer_id = g_timeout_add(15, gif_paintable_tick, self);
            } else {
                self->early_retries = 0;
                gif_paintable_schedule(self);
            }
        }
    }
    return G_SOURCE_REMOVE;
}

static void gif_paintable_set_state(EmoconGifPaintable *self, bool in_view, bool play) {
    if (!self) return;
    if (!in_view) {
        gif_paintable_unload(self);
        return;
    }
    if (!gif_paintable_ensure_loaded(self)) return;
    if (play) {
        if (self->playing) return;
        self->playing = true;
        if (!self->timer_id) gif_paintable_schedule(self);
    } else {
        self->playing = false;
        if (self->timer_id) {
            g_source_remove(self->timer_id);
            self->timer_id = 0;
        }
    }
}

static void gif_paintable_snapshot(GdkPaintable *paintable, GdkSnapshot *snapshot, double width, double height) {
    EmoconGifPaintable *self = EMOCON_GIF_PAINTABLE(paintable);
    /* Never eagerly decode inside snapshot(): GTK4 snapshots children inside GtkViewport even
     * when clipped offscreen. Only emocon_gif_sync_playback() loads animations for in-view cards! */
    if (self->cur_tex) {
        gdk_paintable_snapshot(GDK_PAINTABLE(self->cur_tex), snapshot, width, height);
    } else {
        GdkRGBA bg = { 0.10f, 0.10f, 0.10f, 1.0f };
        gtk_snapshot_append_color(snapshot, &bg, &GRAPHENE_RECT_INIT(0.0f, 0.0f, (float)width, (float)height));
    }
}

static int gif_paintable_get_intrinsic_width(GdkPaintable *paintable) {
    EmoconGifPaintable *self = EMOCON_GIF_PAINTABLE(paintable);
    return self->nat_w > 0 ? self->nat_w : 160;
}

static int gif_paintable_get_intrinsic_height(GdkPaintable *paintable) {
    EmoconGifPaintable *self = EMOCON_GIF_PAINTABLE(paintable);
    return self->nat_h > 0 ? self->nat_h : 100;
}

static double gif_paintable_get_intrinsic_aspect_ratio(GdkPaintable *paintable) {
    EmoconGifPaintable *self = EMOCON_GIF_PAINTABLE(paintable);
    if (self->nat_w > 0 && self->nat_h > 0) return (double)self->nat_w / (double)self->nat_h;
    return 1.6;
}

static void gif_paintable_iface_init(GdkPaintableInterface *iface) {
    iface->snapshot = gif_paintable_snapshot;
    iface->get_intrinsic_width = gif_paintable_get_intrinsic_width;
    iface->get_intrinsic_height = gif_paintable_get_intrinsic_height;
    iface->get_intrinsic_aspect_ratio = gif_paintable_get_intrinsic_aspect_ratio;
}

static void emocon_gif_paintable_dispose(GObject *obj) {
    EmoconGifPaintable *self = EMOCON_GIF_PAINTABLE(obj);
    gif_paintable_unload(self);
    g_clear_pointer(&self->path, g_free);
    G_OBJECT_CLASS(emocon_gif_paintable_parent_class)->dispose(obj);
}

static void emocon_gif_paintable_class_init(EmoconGifPaintableClass *klass) {
    GObjectClass *oc = G_OBJECT_CLASS(klass);
    oc->dispose = emocon_gif_paintable_dispose;
}

static void emocon_gif_paintable_init(EmoconGifPaintable *self) {
    self->nat_w = 160;
    self->nat_h = 100;
}

static EmoconGifPaintable *gif_paintable_new_lazy(const char *path, int w, int h) {
    if (!path || !*path) return NULL;
    EmoconGifPaintable *self = g_object_new(EMOCON_TYPE_GIF_PAINTABLE, NULL);
    self->path = g_strdup(path);
    self->nat_w = w > 0 ? w : 160;
    self->nat_h = h > 0 ? h : 100;
    return self;
}

/* ---- Visibility & Hover Playback Culling ---- */

typedef struct {
    AppCtx *ctx;
    GtkWidget *card;
    GtkEventController *mot;
    gulong enter_id;
    gulong leave_id;
    EmoconGifPaintable *paintable;
    bool hovered;
    bool is_online;
} GifSlot;

static void gif_slot_free(gpointer p) {
    GifSlot *s = (GifSlot *)p;
    if (!s) return;
    if (s->mot) {
        if (s->enter_id) g_signal_handler_disconnect(s->mot, s->enter_id);
        if (s->leave_id) g_signal_handler_disconnect(s->mot, s->leave_id);
        g_object_unref(s->mot);
        s->mot = NULL;
    }
    if (s->paintable) {
        gif_paintable_unload(s->paintable);
        g_object_unref(s->paintable);
    }
    g_free(s);
}

static void on_gif_card_enter(GtkEventControllerMotion *m, double x, double y, gpointer data) {
    (void)m; (void)x; (void)y;
    GifSlot *s = (GifSlot *)data;
    if (!s || !s->ctx) return;
    s->hovered = true;
    emocon_gif_sync_playback(s->ctx);
}

static void on_gif_card_leave(GtkEventControllerMotion *m, gpointer data) {
    (void)m;
    GifSlot *s = (GifSlot *)data;
    if (!s || !s->ctx) return;
    s->hovered = false;
    emocon_gif_sync_playback(s->ctx);
}

static void gif_slot_attach(AppCtx *ctx, GtkWidget *card, EmoconGifPaintable *p, bool is_online) {
    if (!p) return;
    if (!ctx || !ctx->gif_slots) {
        g_object_unref(p);
        return;
    }
    GifSlot *slot = g_new0(GifSlot, 1);
    slot->ctx = ctx;
    slot->card = card;
    slot->paintable = p; /* takes ownership */
    slot->is_online = is_online;
    if (card) {
        GtkEventController *mot = gtk_event_controller_motion_new();
        slot->mot = g_object_ref(mot);
        slot->enter_id = g_signal_connect(mot, "enter", G_CALLBACK(on_gif_card_enter), slot);
        slot->leave_id = g_signal_connect(mot, "leave", G_CALLBACK(on_gif_card_leave), slot);
        gtk_widget_add_controller(card, mot);
    }
    g_ptr_array_add(ctx->gif_slots, slot);
}

static void emocon_gif_clear_online_slots(AppCtx *ctx) {
    if (!ctx || !ctx->gif_slots) return;
    for (int i = (int)ctx->gif_slots->len - 1; i >= 0; i--) {
        GifSlot *s = (GifSlot *)g_ptr_array_index(ctx->gif_slots, (guint)i);
        if (s && s->is_online) {
            g_ptr_array_remove_index_fast(ctx->gif_slots, (guint)i);
        }
    }
}

void emocon_gif_init(AppCtx *ctx) {
    if (!ctx) return;
    if (!ctx->gif_slots) {
        ctx->gif_slots = g_ptr_array_new_with_free_func(gif_slot_free);
    }
}

void emocon_gif_clear_slots(AppCtx *ctx) {
    if (!ctx) return;
    ctx->gif_sync_retry_count = 0;
    if (ctx->gif_sync_retry_id) {
        g_source_remove(ctx->gif_sync_retry_id);
        ctx->gif_sync_retry_id = 0;
    }
    if (!ctx->gif_slots) return;
    g_ptr_array_set_size(ctx->gif_slots, 0);
}

static gboolean gif_sync_retry_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->gif_sync_retry_id = 0;
    if (ctx->running) emocon_gif_sync_playback(ctx);
    return G_SOURCE_REMOVE;
}

void emocon_gif_pause_all(AppCtx *ctx, bool unload_animations) {
    if (!ctx || !ctx->gif_slots) return;
    for (guint i = 0; i < ctx->gif_slots->len; i++) {
        GifSlot *s = (GifSlot *)g_ptr_array_index(ctx->gif_slots, i);
        if (s && s->paintable) {
            if (unload_animations) gif_paintable_unload(s->paintable);
            else gif_paintable_set_state(s->paintable, true, false);
        }
    }
}

void emocon_gif_sync_playback(AppCtx *ctx) {
    if (!ctx || !ctx->gif_slots || ctx->gif_slots->len == 0) return;
    if (!ctx->running || !ctx->win || !gtk_widget_get_visible(ctx->win)
        || ctx->in_settings || ctx->in_shortcuts) {
        emocon_gif_pause_all(ctx, true);
        return;
    }
    bool hover_only = (strcmp(ctx->gif_animate_mode, "hover") == 0);
    double view_top = 0.0, view_bot = 600.0;
    if (ctx->scroll) {
        GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ctx->scroll));
        if (adj) {
            view_top = gtk_adjustment_get_value(adj) - 48.0;
            double page = gtk_adjustment_get_page_size(adj);
            view_bot = view_top + (page > 10.0 ? page : 400.0) + 96.0;
        }
    }
    bool any_unallocated = false;
    for (guint i = 0; i < ctx->gif_slots->len; i++) {
        GifSlot *s = (GifSlot *)g_ptr_array_index(ctx->gif_slots, i);
        if (!s || !s->paintable || !s->card) continue;
        bool in_view = false;
        if (!ctx->content_box || !gtk_widget_get_mapped(s->card)) {
            any_unallocated = true;
            continue;
        }
        int h = gtk_widget_get_height(s->card);
        if (h <= 0) {
            /* Wait for first GTK layout allocation before loading offscreen cards */
            any_unallocated = true;
            continue;
        }
        graphene_point_t pt;
        if (gtk_widget_compute_point(s->card, ctx->content_box, &GRAPHENE_POINT_INIT(0.0f, 0.0f), &pt)) {
            in_view = ((double)pt.y + (double)h >= view_top) && ((double)pt.y <= view_bot);
        }
        bool should_play = in_view;
        if (hover_only) {
            should_play = in_view && (s->hovered || gtk_widget_has_css_class(s->card, "emocon-cell-selected"));
        }
        gif_paintable_set_state(s->paintable, in_view, should_play);
    }
    if (any_unallocated && ctx->gif_sync_retry_count < 30) {
        ctx->gif_sync_retry_count++;
        if (!ctx->gif_sync_retry_id) {
            ctx->gif_sync_retry_id = g_timeout_add(30, gif_sync_retry_cb, ctx);
        }
    } else if (!any_unallocated) {
        ctx->gif_sync_retry_count = 0;
    }
}

GtkWidget *emocon_gif_create_picture(AppCtx *ctx, GtkWidget *card, const char *gif_path, int target_h, int img_w, int img_h) {
    GtkWidget *pic = gtk_picture_new();
    gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
    gtk_picture_set_can_shrink(GTK_PICTURE(pic), TRUE);
    gtk_widget_add_css_class(pic, "emocon-gif-thumb");
    gtk_widget_set_size_request(pic, 0, target_h > 0 ? target_h : 96);
    gtk_widget_set_hexpand(pic, TRUE);
    gtk_widget_set_overflow(pic, GTK_OVERFLOW_HIDDEN);

    EmoconGifPaintable *p = gif_paintable_new_lazy(gif_path, img_w, img_h);
    if (p) {
        gtk_picture_set_paintable(GTK_PICTURE(pic), GDK_PAINTABLE(p));
        gif_slot_attach(ctx, card, p, false);
    }
    return pic;
}

/* ---- Content Provider (GFile text/uri-list + raw image/gif) & Drag-and-Drop ---- */

static GdkContentProvider *make_gif_content_provider(const char *gif_path) {
    if (!gif_path || !*gif_path) return NULL;
    GFile *gf = g_file_new_for_path(gif_path);
    GValue fv = G_VALUE_INIT;
    g_value_init(&fv, G_TYPE_FILE);
    g_value_set_object(&fv, gf);
    GdkContentProvider *p_file = gdk_content_provider_new_for_value(&fv);
    g_value_unset(&fv);
    g_object_unref(gf);

    char *raw = NULL;
    gsize len = 0;
    if (g_file_get_contents(gif_path, &raw, &len, NULL) && raw && len > 0) {
        GBytes *gb = g_bytes_new_take(raw, len);
        GdkContentProvider *p_bytes = gdk_content_provider_new_for_bytes("image/gif", gb);
        g_bytes_unref(gb);
        GdkContentProvider *arr[2] = { p_file, p_bytes };
        return gdk_content_provider_new_union(arr, 2);
    }
    g_free(raw);
    return p_file;
}

void emocon_gif_copy_file_to_clipboard(AppCtx *ctx, const char *gif_path) {
    if (!ctx || !gif_path || !*gif_path || emocon_delivery_disabled_for_test()) return;
    GdkContentProvider *prov = make_gif_content_provider(gif_path);
    if (!prov) return;
    GdkDisplay *disp = gdk_display_get_default();
    GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
    if (cb) {
        emocon_gif_discard_pending_restore(ctx);
        emocon_arm_clip_suppress(ctx);
        gdk_clipboard_set_content(cb, prov);
        if (disp) gdk_display_flush(disp);
    }
    g_object_unref(prov);
}

static GdkContentProvider *on_gif_drag_prepare(GtkDragSource *src, double x, double y, gpointer data) {
    (void)src; (void)x; (void)y;
    const char *path = (const char *)data;
    return make_gif_content_provider(path);
}

static void drag_path_free(gpointer p, GClosure *c) {
    (void)c;
    g_free(p);
}

void emocon_gif_attach_drag_source(GtkWidget *w, const char *gif_path) {
    if (!w || !gif_path || !*gif_path) return;
    GtkDragSource *ds = gtk_drag_source_new();
    gtk_drag_source_set_actions(ds, GDK_ACTION_COPY);
    g_signal_connect_data(ds, "prepare", G_CALLBACK(on_gif_drag_prepare), g_strdup(gif_path), drag_path_free, 0);
    gtk_widget_add_controller(w, GTK_EVENT_CONTROLLER(ds));
}

static bool file_within_gif_limit(GFile *gf) {
    if (!gf) return false;
    GFileInfo *fi = g_file_query_info(gf, G_FILE_ATTRIBUTE_STANDARD_SIZE, G_FILE_QUERY_INFO_NONE, NULL, NULL);
    if (!fi) return false;
    goffset sz = g_file_info_get_size(fi);
    g_object_unref(fi);
    return (sz > 14 && (gsize)sz <= EMOCON_MAX_GIF_DL_BYTES);
}

static gboolean on_gif_drop_files(GtkDropTarget *dt, const GValue *val, double x, double y, gpointer data) {
    (void)dt; (void)x; (void)y;
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !val || !G_VALUE_HOLDS(val, GDK_TYPE_FILE_LIST)) return FALSE;
    GdkFileList *fl = (GdkFileList *)g_value_get_boxed(val);
    if (!fl) return FALSE;
    GSList *files = gdk_file_list_get_files(fl);
    int imported = 0;
    int skipped_large = 0;
    for (GSList *l = files; l != NULL; l = l->next) {
        GFile *gf = G_FILE(l->data);
        if (!file_within_gif_limit(gf)) {
            skipped_large++;
            continue;
        }
        char *p = gf ? g_file_get_path(gf) : NULL;
        if (p) {
            char *ep = emocon_escape_tsv(p);
            emocon_queue_cmdf(ctx, "GIF_IMPORT\t%s\t\tReactions\t\t\t0", ep);
            g_free(ep);
            g_free(p);
            imported++;
        }
    }
    g_slist_free(files);
    if (imported > 0) {
        if (strcmp(ctx->page, "gifs") == 0) {
            emocon_request_chips(ctx, "gifs");
            emocon_request_view(ctx, false);
        }
        if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Imported dropped GIF(s) ✓");
        }
        return TRUE;
    }
    if (skipped_large > 0 && ctx->footer_label) {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Skipped file > 25 MB GIF limit");
    }
    return FALSE;
}

void emocon_gif_attach_drop_target(AppCtx *ctx, GtkWidget *target) {
    if (!ctx || !target) return;
    GtkDropTarget *dt = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    g_signal_connect(dt, "drop", G_CALLBACK(on_gif_drop_files), ctx);
    gtk_widget_add_controller(target, GTK_EVENT_CONTROLLER(dt));
}

/* ---- Race-Safe Animated GIF Paste + Automatic Previous-Clipboard Restore ---- */

static void clear_saved_clipboard(AppCtx *ctx) {
    if (!ctx) return;
    if (ctx->gif_restore_clip_id) {
        g_source_remove(ctx->gif_restore_clip_id);
        ctx->gif_restore_clip_id = 0;
    }
    if (ctx->gif_close_after_id) {
        g_source_remove(ctx->gif_close_after_id);
        ctx->gif_close_after_id = 0;
    }
    ctx->gif_clip_active = false;
    ctx->gif_close_after_restore = false;
    g_clear_pointer(&ctx->saved_clip_text, g_free);
    g_clear_object(&ctx->saved_clip_tex);
}

void emocon_gif_cancel_pending_restore(AppCtx *ctx) {
    if (!ctx || !ctx->gif_clip_active) return;
    bool close_now = ctx->gif_close_after_restore;
    clear_saved_clipboard(ctx);
    if (close_now && ctx->running) {
        emocon_hide_or_quit(ctx);
    }
}

void emocon_gif_invalidate_snapshot(AppCtx *ctx) {
    if (!ctx) return;
    ctx->gif_snap_seq++;
    ctx->gif_snap_in_flight = false;
    g_clear_pointer(&ctx->gif_pending_path, g_free);
    ctx->gif_pending_is_text = false;
    g_clear_pointer(&ctx->gif_pending_msg, g_free);
}

void emocon_gif_discard_pending_restore(AppCtx *ctx) {
    emocon_gif_invalidate_snapshot(ctx);
    clear_saved_clipboard(ctx);
}

static gboolean finish_close_after_restore_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->gif_close_after_id = 0;
    if (ctx->running) {
        emocon_hide_or_quit(ctx);
    }
    return G_SOURCE_REMOVE;
}

static gboolean restore_saved_clipboard_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->gif_restore_clip_id = 0;
    bool should_close = ctx->gif_close_after_restore;
    bool still_ours = ctx->gif_clip_active;
    ctx->gif_clip_active = false;
    ctx->gif_close_after_restore = false;

    if (!ctx->running) {
        clear_saved_clipboard(ctx);
        return G_SOURCE_REMOVE;
    }
    GdkDisplay *disp = gdk_display_get_default();
    GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
    /* Only overwrite clipboard if our placed GIF still owns it (user didn't copy something new!) */
    bool restored = false;
    if (cb && still_ours && gdk_clipboard_is_local(cb)) {
        if (ctx->saved_clip_tex) {
            emocon_arm_clip_suppress(ctx);
            gdk_clipboard_set_texture(cb, ctx->saved_clip_tex);
            if (disp) gdk_display_flush(disp);
            restored = true;
        } else if (ctx->saved_clip_text) {
            emocon_arm_clip_suppress(ctx);
            gdk_clipboard_set_text(cb, ctx->saved_clip_text);
            if (disp) gdk_display_flush(disp);
            restored = true;
        }
    }
    g_clear_pointer(&ctx->saved_clip_text, g_free);
    g_clear_object(&ctx->saved_clip_tex);

    if (should_close) {
        if (ctx->keep_in_background || !restored) {
            emocon_hide_or_quit(ctx);
        } else {
            /* Give the session clipboard manager a brief window to claim the restored selection before exit */
            if (ctx->gif_close_after_id) g_source_remove(ctx->gif_close_after_id);
            ctx->gif_close_after_id = g_timeout_add(150, finish_close_after_restore_cb, ctx);
        }
    }
    return G_SOURCE_REMOVE;
}

typedef struct {
    AppCtx *ctx;
    char *path;
    bool is_plain_text;
    char *pasted_msg;
    bool should_close;
    bool restore_clipboard;
    uint64_t target_token;
    uint64_t show_gen;
    uint64_t snap_seq;
    GCancellable *cancel;
} GifDeliverReq;

static void gif_deliver_req_free(GifDeliverReq *req) {
    if (!req) return;
    g_free(req->path);
    g_clear_object(&req->cancel);
    g_free(req->pasted_msg);
    g_free(req);
}

static void plain_text_deliver_now(
    AppCtx *ctx, const char *text, bool should_close, bool restore_clipboard,
    uint64_t target_token, const char *pasted_msg)
{
    if (!ctx || !ctx->running || !text || !*text) return;
    GdkDisplay *disp = gdk_display_get_default();
    GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
    if (cb) {
        emocon_arm_clip_suppress(ctx);
        gdk_clipboard_set_text(cb, text);
        if (disp) gdk_display_flush(disp);
    }

    bool had_focus = (ctx->search_active || gtk_window_is_active(GTK_WINDOW(ctx->win)));
    if (had_focus) {
        ctx->search_active = false;
        ctx->esc_cleared_search = false;
        gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
    }

    bool verified_target = (target_token != 0 && target_token != EMOCON_TARGET_INVALID);
    bool has_saved = restore_clipboard && verified_target
        && (ctx->saved_clip_text != NULL || ctx->saved_clip_tex != NULL);
    const char *ok_msg = (pasted_msg && pasted_msg[0]) ? pasted_msg : "Pasted ✓";
    bool auto_pasted = emocon_finish_clipboard_paste_delivery_for_target(
        ctx, had_focus, has_saved ? false : should_close, true, target_token,
        ok_msg,
        "Copied to clipboard · press " EMOCON_PASTE_KEY " to paste");

    if (auto_pasted && has_saved) {
        ctx->gif_clip_active = true;
        ctx->gif_close_after_restore = should_close;
        if (ctx->gif_restore_clip_id) g_source_remove(ctx->gif_restore_clip_id);
        ctx->gif_restore_clip_id = g_timeout_add(450, restore_saved_clipboard_cb, ctx);
    } else {
        clear_saved_clipboard(ctx);
    }
}

static void gif_deliver_now(
    AppCtx *ctx, const char *path, bool should_close, bool restore_clipboard, uint64_t target_token)
{
    if (!ctx || !ctx->running || !path || !*path) return;
    GdkContentProvider *prov = make_gif_content_provider(path);
    if (!prov) return;
    GdkDisplay *disp = gdk_display_get_default();
    GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
    if (cb) {
        emocon_arm_clip_suppress(ctx);
        gdk_clipboard_set_content(cb, prov);
        if (disp) gdk_display_flush(disp);
    }
    g_object_unref(prov);

    bool had_focus = (ctx->search_active || gtk_window_is_active(GTK_WINDOW(ctx->win)));
    if (had_focus) {
        ctx->search_active = false;
        ctx->esc_cleared_search = false;
        gtk_window_set_focus(GTK_WINDOW(ctx->win), NULL);
        if (ctx->xid) emocon_x11_set_accept_input(ctx->xid, false);
    }

    /* Only auto-restore prior clipboard when a target-verified backend (target_token != 0, e.g.
     * GNOME bridge v2 or Win32) handles paste; on unverified opt-in VK (target_token == 0), keep
     * the GIF on clipboard so a non-editable recipient never loses the user's GIF! */
    bool verified_target = (target_token != 0 && target_token != EMOCON_TARGET_INVALID);
    bool has_saved = restore_clipboard && verified_target
        && (ctx->saved_clip_text != NULL || ctx->saved_clip_tex != NULL);
    /* Defer auto-close when we plan to restore the prior clipboard so we finish restoring BEFORE quitting! */
    bool auto_pasted = emocon_finish_clipboard_paste_delivery_for_target(
        ctx, had_focus, has_saved ? false : should_close, true, target_token,
        has_saved ? "GIF placed ✓ (clipboard preserved)" : "GIF pasted ✓",
        "GIF copied · press " EMOCON_PASTE_KEY " to paste");

    /* Only restore the user's prior clipboard when automated paste fired; on plain X11
     * where the user must press Ctrl+V manually, leave the GIF on the clipboard! */
    if (auto_pasted && has_saved) {
        ctx->gif_clip_active = true;
        ctx->gif_close_after_restore = should_close;
        if (ctx->gif_restore_clip_id) g_source_remove(ctx->gif_restore_clip_id);
        ctx->gif_restore_clip_id = g_timeout_add(450, restore_saved_clipboard_cb, ctx);
    } else {
        clear_saved_clipboard(ctx);
        /* Do NOT close immediately here: when !has_saved, emocon_finish_clipboard_paste_delivery
         * already received should_close and scheduled the delayed post-paste close so the
         * GNOME bridge's 90ms Ctrl+V timer fires before Emocon exits. */
    }
}

static void finish_snapshot_and_deliver(GifDeliverReq *req, char *txt, GdkTexture *tex) {
    AppCtx *ctx = req->ctx;
    /* Ignore snapshots superseded by a later immediate delivery, discard, or new snapshot! */
    if (g_cancellable_is_cancelled(req->cancel) || !ctx || !ctx->running || req->snap_seq != ctx->gif_snap_seq) {
        g_free(txt);
        if (tex) g_object_unref(tex);
        gif_deliver_req_free(req);
        return;
    }
    if (ctx && ctx->running) {
        ctx->gif_snap_in_flight = false;
        /* Validate the snapshot's OWN picker generation FIRST so a newly opened picker cycle
         * NEVER inherits stale clipboard contents from a previous cycle! */
        if (req->show_gen != ctx->show_generation) {
            g_free(txt);
            if (tex) g_object_unref(tex);
            if (ctx->gif_pending_path && ctx->win && gtk_widget_get_visible(ctx->win)
                && ctx->gif_pending_show_gen == ctx->show_generation) {
                char *next_path = ctx->gif_pending_path;
                bool next_is_text = ctx->gif_pending_is_text;
                char *next_msg = ctx->gif_pending_msg;
                bool next_close = ctx->gif_pending_close;
                uint64_t next_tok = ctx->gif_pending_target_token;
                bool next_restore = req->restore_clipboard;
                ctx->gif_pending_path = NULL;
                ctx->gif_pending_is_text = false;
                ctx->gif_pending_msg = NULL;
                gif_deliver_req_free(req);
                /* Take a fresh clipboard snapshot for the new picker cycle's pending selection! */
                if (next_is_text) {
                    emocon_deliver_clipboard_text(ctx, next_path, next_close, next_restore, next_msg);
                } else {
                    emocon_deliver_gif_file_for_target(ctx, next_path, next_close, next_restore, true, next_tok);
                }
                g_free(next_path);
                g_free(next_msg);
                return;
            }
            g_clear_pointer(&ctx->gif_pending_path, g_free);
            ctx->gif_pending_is_text = false;
            g_clear_pointer(&ctx->gif_pending_msg, g_free);
            gif_deliver_req_free(req);
            return;
        }
        /* Same picker generation: if user clicked a second item while snapshot was in flight, deliver latest */
        char *deliver_payload = req->path;
        bool deliver_is_text = req->is_plain_text;
        const char *deliver_msg = req->pasted_msg;
        bool deliver_close = req->should_close;
        uint64_t deliver_tok = req->target_token;
        uint64_t deliver_gen = req->show_gen;
        if (ctx->gif_pending_path) {
            deliver_payload = ctx->gif_pending_path;
            deliver_is_text = ctx->gif_pending_is_text;
            deliver_msg = ctx->gif_pending_msg;
            deliver_close = ctx->gif_pending_close;
            deliver_tok = ctx->gif_pending_target_token;
            deliver_gen = ctx->gif_pending_show_gen;
        }
        /* Abort stale deliveries if the picker was hidden/dismissed while snapshot ran! */
        if (!ctx->win || !gtk_widget_get_visible(ctx->win) || deliver_gen != ctx->show_generation) {
            g_free(txt);
            if (tex) g_object_unref(tex);
            g_clear_pointer(&ctx->gif_pending_path, g_free);
            ctx->gif_pending_is_text = false;
            g_clear_pointer(&ctx->gif_pending_msg, g_free);
            gif_deliver_req_free(req);
            return;
        }
        g_clear_pointer(&ctx->saved_clip_text, g_free);
        g_clear_object(&ctx->saved_clip_tex);
        ctx->saved_clip_text = txt;
        ctx->saved_clip_tex = tex;
        if (deliver_is_text) {
            plain_text_deliver_now(ctx, deliver_payload, deliver_close, req->restore_clipboard, deliver_tok, deliver_msg);
        } else {
            gif_deliver_now(ctx, deliver_payload, deliver_close, req->restore_clipboard, deliver_tok);
        }
        g_clear_pointer(&ctx->gif_pending_path, g_free);
        ctx->gif_pending_is_text = false;
        g_clear_pointer(&ctx->gif_pending_msg, g_free);
    } else {
        g_free(txt);
        if (tex) g_object_unref(tex);
    }
    gif_deliver_req_free(req);
}

static void on_saved_clip_text_ready(GObject *src, GAsyncResult *res, gpointer data) {
    GifDeliverReq *req = (GifDeliverReq *)data;
    GError *err = NULL;
    char *txt = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(src), res, &err);
    if (err) {
        bool cancelled = g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED);
        g_error_free(err);
        g_free(txt);
        if (cancelled) {
            /* Do not touch req->ctx on cancel: emocon_gif_cleanup already reset snapshot state before free */
            gif_deliver_req_free(req);
            return;
        }
        txt = NULL;
    }
    finish_snapshot_and_deliver(req, txt, NULL);
}

static void on_saved_clip_tex_ready(GObject *src, GAsyncResult *res, gpointer data) {
    GifDeliverReq *req = (GifDeliverReq *)data;
    GError *err = NULL;
    GdkTexture *tex = gdk_clipboard_read_texture_finish(GDK_CLIPBOARD(src), res, &err);
    if (err) {
        bool cancelled = g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED);
        g_error_free(err);
        if (tex) g_object_unref(tex);
        if (cancelled) {
            /* Do not touch req->ctx on cancel: emocon_gif_cleanup already reset snapshot state before free */
            gif_deliver_req_free(req);
            return;
        }
        tex = NULL;
    }
    finish_snapshot_and_deliver(req, NULL, tex);
}

void emocon_deliver_clipboard_text(
    AppCtx *ctx, const char *text, bool should_close, bool restore_clipboard, const char *pasted_msg)
{
    if (!ctx || !text || !*text || emocon_skip_delivery_for_test(ctx, should_close)) return;
    if (!ctx->win || !gtk_widget_get_visible(ctx->win)) return;

    uint64_t target_token = emocon_bridge_peek_target();
    uint64_t show_gen = ctx->show_generation;
    bool verified_target = (target_token != 0 && target_token != EMOCON_TARGET_INVALID);
    bool want_restore = restore_clipboard && verified_target;

    if (!want_restore) {
        emocon_gif_discard_pending_restore(ctx);
        clear_saved_clipboard(ctx);
        plain_text_deliver_now(ctx, text, should_close, false, target_token, pasted_msg);
        return;
    }

    if (ctx->gif_clip_active && (ctx->saved_clip_text != NULL || ctx->saved_clip_tex != NULL)) {
        if (ctx->gif_restore_clip_id) {
            g_source_remove(ctx->gif_restore_clip_id);
            ctx->gif_restore_clip_id = 0;
        }
        if (ctx->gif_close_after_id) {
            g_source_remove(ctx->gif_close_after_id);
            ctx->gif_close_after_id = 0;
        }
        plain_text_deliver_now(ctx, text, should_close, true, target_token, pasted_msg);
        return;
    }

    if (ctx->gif_snap_in_flight) {
        g_free(ctx->gif_pending_path);
        g_free(ctx->gif_pending_msg);
        ctx->gif_pending_path = g_strdup(text);
        ctx->gif_pending_is_text = true;
        ctx->gif_pending_msg = g_strdup(pasted_msg ? pasted_msg : "Pasted ✓");
        ctx->gif_pending_close = should_close;
        ctx->gif_pending_target_token = target_token;
        ctx->gif_pending_show_gen = show_gen;
        return;
    }

    GdkDisplay *disp = gdk_display_get_default();
    GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
    GdkContentFormats *fmts = cb ? gdk_clipboard_get_formats(cb) : NULL;
    if (cb && fmts) {
        bool is_concealed = gdk_content_formats_contain_mime_type(fmts, "x-kde-passwordManagerHint")
            || gdk_content_formats_contain_mime_type(fmts, "application/x-nspasteboard-concealed");
        if (!is_concealed) {
            if (!ctx->gif_cancellable) ctx->gif_cancellable = g_cancellable_new();
            if (gdk_content_formats_contain_gtype(fmts, GDK_TYPE_TEXTURE)
                || gdk_content_formats_contain_mime_type(fmts, "image/png")
                || gdk_content_formats_contain_mime_type(fmts, "image/jpeg")) {
                ctx->gif_snap_in_flight = true;
                uint64_t seq = ++ctx->gif_snap_seq;
                GifDeliverReq *req = g_new0(GifDeliverReq, 1);
                req->cancel = g_object_ref(ctx->gif_cancellable);
                req->ctx = ctx;
                req->path = g_strdup(text);
                req->is_plain_text = true;
                req->pasted_msg = g_strdup(pasted_msg ? pasted_msg : "Pasted ✓");
                req->should_close = should_close;
                req->restore_clipboard = true;
                req->target_token = target_token;
                req->show_gen = show_gen;
                req->snap_seq = seq;
                gdk_clipboard_read_texture_async(cb, ctx->gif_cancellable, on_saved_clip_tex_ready, req);
                return;
            }
            if (gdk_content_formats_contain_gtype(fmts, G_TYPE_STRING)
                || gdk_content_formats_contain_mime_type(fmts, "text/plain;charset=utf-8")
                || gdk_content_formats_contain_mime_type(fmts, "text/plain")) {
                ctx->gif_snap_in_flight = true;
                uint64_t seq = ++ctx->gif_snap_seq;
                GifDeliverReq *req = g_new0(GifDeliverReq, 1);
                req->cancel = g_object_ref(ctx->gif_cancellable);
                req->ctx = ctx;
                req->path = g_strdup(text);
                req->is_plain_text = true;
                req->pasted_msg = g_strdup(pasted_msg ? pasted_msg : "Pasted ✓");
                req->should_close = should_close;
                req->restore_clipboard = true;
                req->target_token = target_token;
                req->show_gen = show_gen;
                req->snap_seq = seq;
                gdk_clipboard_read_text_async(cb, ctx->gif_cancellable, on_saved_clip_text_ready, req);
                return;
            }
        }
    }
    emocon_gif_invalidate_snapshot(ctx);
    clear_saved_clipboard(ctx);
    plain_text_deliver_now(ctx, text, should_close, false, target_token, pasted_msg);
}

void emocon_deliver_gif_file_for_target(
    AppCtx *ctx, const char *path, bool should_close, bool restore_clipboard,
    bool has_preset_token, uint64_t preset_token)
{
    if (!ctx || !path || !*path || emocon_skip_delivery_for_test(ctx, should_close)) return;
    if (!ctx->win || !gtk_widget_get_visible(ctx->win)) return;

    /* Preserve an explicitly captured pick-time token (even 0 or INVALID) without reacquiring a new target! */
    uint64_t target_token = has_preset_token ? preset_token : emocon_bridge_peek_target();
    uint64_t show_gen = ctx->show_generation;

    if (!restore_clipboard) {
        emocon_gif_discard_pending_restore(ctx);
    }
    if (restore_clipboard) {
        /* Consecutive GIF pick before restore fired: preserve original saved clipboard & restart delay! */
        if (ctx->gif_clip_active && (ctx->saved_clip_text != NULL || ctx->saved_clip_tex != NULL)) {
            if (ctx->gif_restore_clip_id) {
                g_source_remove(ctx->gif_restore_clip_id);
                ctx->gif_restore_clip_id = 0;
            }
            if (ctx->gif_close_after_id) {
                g_source_remove(ctx->gif_close_after_id);
                ctx->gif_close_after_id = 0;
            }
            gif_deliver_now(ctx, path, should_close, true, target_token);
            return;
        }
        /* Snapshot already in flight: update pending target instead of re-reading our own GIF */
        if (ctx->gif_snap_in_flight) {
            g_free(ctx->gif_pending_path);
            g_clear_pointer(&ctx->gif_pending_msg, g_free);
            ctx->gif_pending_path = g_strdup(path);
            ctx->gif_pending_is_text = false;
            ctx->gif_pending_close = should_close;
            ctx->gif_pending_target_token = target_token;
            ctx->gif_pending_show_gen = show_gen;
            return;
        }

        GdkDisplay *disp = gdk_display_get_default();
        GdkClipboard *cb = disp ? gdk_display_get_clipboard(disp) : NULL;
        GdkContentFormats *fmts = cb ? gdk_clipboard_get_formats(cb) : NULL;
        if (cb && fmts) {
            bool is_concealed = gdk_content_formats_contain_mime_type(fmts, "x-kde-passwordManagerHint")
                || gdk_content_formats_contain_mime_type(fmts, "application/x-nspasteboard-concealed");
            if (!is_concealed) {
                if (!ctx->gif_cancellable) ctx->gif_cancellable = g_cancellable_new();
                if (gdk_content_formats_contain_gtype(fmts, GDK_TYPE_TEXTURE)
                    || gdk_content_formats_contain_mime_type(fmts, "image/png")
                    || gdk_content_formats_contain_mime_type(fmts, "image/jpeg")) {
                    ctx->gif_snap_in_flight = true;
                    uint64_t seq = ++ctx->gif_snap_seq;
                    GifDeliverReq *req = g_new0(GifDeliverReq, 1);
                    req->cancel = g_object_ref(ctx->gif_cancellable);
                    req->ctx = ctx;
                    req->path = g_strdup(path);
                    req->should_close = should_close;
                    req->restore_clipboard = true;
                    req->target_token = target_token;
                    req->show_gen = show_gen;
                    req->snap_seq = seq;
                    gdk_clipboard_read_texture_async(cb, ctx->gif_cancellable, on_saved_clip_tex_ready, req);
                    return;
                }
                if (gdk_content_formats_contain_gtype(fmts, G_TYPE_STRING)
                    || gdk_content_formats_contain_mime_type(fmts, "text/plain;charset=utf-8")
                    || gdk_content_formats_contain_mime_type(fmts, "text/plain")) {
                    ctx->gif_snap_in_flight = true;
                    uint64_t seq = ++ctx->gif_snap_seq;
                    GifDeliverReq *req = g_new0(GifDeliverReq, 1);
                    req->cancel = g_object_ref(ctx->gif_cancellable);
                    req->ctx = ctx;
                    req->path = g_strdup(path);
                    req->should_close = should_close;
                    req->restore_clipboard = true;
                    req->target_token = target_token;
                    req->show_gen = show_gen;
                    req->snap_seq = seq;
                    gdk_clipboard_read_text_async(cb, ctx->gif_cancellable, on_saved_clip_text_ready, req);
                    return;
                }
            }
        }
    }
    emocon_gif_invalidate_snapshot(ctx);
    clear_saved_clipboard(ctx);
    gif_deliver_now(ctx, path, should_close, false, target_token);
}

void emocon_deliver_gif_file(AppCtx *ctx, const char *path, bool should_close, bool restore_clipboard) {
    emocon_deliver_gif_file_for_target(ctx, path, should_close, restore_clipboard, false, 0);
}

/* ---- Native Local GIF Multi-File Chooser ---- */

static void on_gif_files_chosen(GObject *src, GAsyncResult *res, gpointer data) {
    g_autoptr(GCancellable) cancel = data;
    GError *err = NULL;
    GListModel *files = gtk_file_dialog_open_multiple_finish(GTK_FILE_DIALOG(src), res, &err);
    AppCtx *ctx = emocon_finish_file_dialog(cancel);
    if (err) {
        g_error_free(err);
        if (files) g_object_unref(files);
        return;
    }
    if (!files || !ctx || !ctx->running) {
        if (files) g_object_unref(files);
        return;
    }
    guint n = g_list_model_get_n_items(files);
    int added = 0;
    int skipped = 0;
    for (guint i = 0; i < n; i++) {
        GFile *gf = G_FILE(g_list_model_get_item(files, i));
        if (!gf) continue;
        if (!file_within_gif_limit(gf)) {
            skipped++;
            g_object_unref(gf);
            continue;
        }
        char *p = g_file_get_path(gf);
        if (p) {
            char *ep = emocon_escape_tsv(p);
            emocon_queue_cmdf(ctx, "GIF_IMPORT\t%s\t\tReactions\t\t\t0", ep);
            g_free(ep);
            g_free(p);
            added++;
        }
        g_object_unref(gf);
    }
    g_object_unref(files);
    if (added > 0) {
        emocon_dismiss_action_sheet(ctx);
        emocon_request_chips(ctx, "gifs");
        emocon_request_view(ctx, false);
    } else if (skipped > 0 && ctx->footer_label) {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Selected file exceeds 25 MB GIF limit");
    }
}

void emocon_gif_open_file_chooser(AppCtx *ctx) {
    if (!ctx || !ctx->win) return;
    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "Import GIF(s) into Emocon Vault");
    GtkFileFilter *flt = gtk_file_filter_new();
    gtk_file_filter_set_name(flt, "Animated GIFs (*.gif)");
    gtk_file_filter_add_mime_type(flt, "image/gif");
    gtk_file_filter_add_pattern(flt, "*.gif");
    gtk_file_filter_add_pattern(flt, "*.GIF");
    GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_list_store_append(filters, flt);
    gtk_file_dialog_set_filters(dlg, G_LIST_MODEL(filters));
    gtk_file_dialog_set_default_filter(dlg, flt);
    g_object_unref(flt);
    g_object_unref(filters);
    GCancellable *cancel = emocon_begin_file_dialog(ctx);
    gtk_file_dialog_open_multiple(dlg, GTK_WINDOW(ctx->win), cancel, on_gif_files_chosen, g_object_ref(cancel));
    g_object_unref(dlg);
}

/* ---- Lazy Async Streaming libsoup-3.0 Helpers (Zero Unbounded Buffering) ---- */

static SoupSession *get_soup_session(AppCtx *ctx) {
    if (!ctx) return NULL;
    if (!ctx->soup_session) {
        SoupSession *s = soup_session_new();
        soup_session_set_timeout(s, 15);
        soup_session_set_user_agent(s, "Emocon/2.2.0 ");
        ctx->soup_session = s;
    }
    return SOUP_SESSION(ctx->soup_session);
}

static bool gif_c_is_abs(const char *p) {
    if (!p || !*p) return false;
#ifdef _WIN32
    if (p[0] == '/' || p[0] == '\\') return true;
    return (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':' && (p[2] == '/' || p[2] == '\\'));
#else
    return p[0] == '/';
#endif
}

static char *gif_data_dir_path(AppCtx *ctx) {
    if (ctx && ctx->gif_dir && ctx->gif_dir[0]) return g_strdup(ctx->gif_dir);
    const char *xdg = g_getenv("XDG_DATA_HOME");
    if (gif_c_is_abs(xdg)) return g_build_filename(xdg, "emocon", "gifs", NULL);
#ifdef _WIN32
    const char *la = g_getenv("LOCALAPPDATA");
    if (gif_c_is_abs(la)) return g_build_filename(la, "emocon", "gifs", NULL);
#endif
    return g_build_filename(g_get_home_dir(), ".local", "share", "emocon", "gifs", NULL);
}

static char *gif_cache_dir_path(AppCtx *ctx) {
    if (ctx && ctx->gif_cache_dir && ctx->gif_cache_dir[0]) return g_strdup(ctx->gif_cache_dir);
    const char *xdg = g_getenv("XDG_CACHE_HOME");
    if (gif_c_is_abs(xdg)) return g_build_filename(xdg, "emocon", "gif-cache", NULL);
#ifdef _WIN32
    const char *la = g_getenv("LOCALAPPDATA");
    if (gif_c_is_abs(la)) return g_build_filename(la, "emocon", "gif-cache", NULL);
#endif
    return g_build_filename(g_get_home_dir(), ".cache", "emocon", "gif-cache", NULL);
}

typedef struct {
    AppCtx *ctx;
    SoupMessage *msg;
    GCancellable *parent_cancel;
    GdkTexture *fallback_tex;
    char *tmp_path;
    char *url;
    char *title;
    char *cat;
    char *tags;
    bool auto_deliver;
    bool should_close;
    bool pin_on_save;
    uint64_t deliver_gen;
    uint64_t target_token;
} GifDownloadJob;

typedef struct {
    uint64_t target_token;
    uint64_t show_gen;
} GifDlTarget;

static gboolean prune_stale_gif_dl_target_cb(gpointer key, gpointer value, gpointer user_data) {
    (void)key;
    GifDlTarget *v = (GifDlTarget *)value;
    uint64_t cur_gen = *(uint64_t *)user_data;
    return (!v || v->show_gen != cur_gen) ? TRUE : FALSE;
}

uint64_t emocon_gif_stash_dl_target(AppCtx *ctx, uint64_t target_token, uint64_t show_gen) {
    if (!ctx) return 0;
    if (!ctx->gif_dl_targets) {
        ctx->gif_dl_targets = g_hash_table_new_full(g_int64_hash, g_int64_equal, g_free, g_free);
    } else {
        if (g_hash_table_size(ctx->gif_dl_targets) >= 32) {
            uint64_t cur_gen = ctx->show_generation;
            g_hash_table_foreach_remove(ctx->gif_dl_targets, prune_stale_gif_dl_target_cb, &cur_gen);
        }
        /* Hard bound (<= 64) even within a single picker generation: evict oldest req_id if full. */
        while (g_hash_table_size(ctx->gif_dl_targets) >= 64) {
            GHashTableIter it;
            gpointer k = NULL, v = NULL;
            guint64 oldest = UINT64_MAX;
            bool found = false;
            g_hash_table_iter_init(&it, ctx->gif_dl_targets);
            while (g_hash_table_iter_next(&it, &k, &v)) {
                guint64 kid = *(guint64 *)k;
                if (!found || kid < oldest) {
                    oldest = kid;
                    found = true;
                }
            }
            if (!found) break;
            g_hash_table_remove(ctx->gif_dl_targets, &oldest);
        }
    }
    uint64_t id = ++ctx->gif_dl_seq;
    guint64 *k = g_new(guint64, 1);
    *k = id;
    GifDlTarget *v = g_new(GifDlTarget, 1);
    v->target_token = target_token;
    v->show_gen = show_gen;
    g_hash_table_replace(ctx->gif_dl_targets, k, v);
    return id;
}

bool emocon_gif_take_dl_target(AppCtx *ctx, uint64_t req_id, uint64_t *out_token, uint64_t *out_gen) {
    if (!ctx || !ctx->gif_dl_targets || req_id == 0) return false;
    guint64 key = req_id;
    GifDlTarget *v = (GifDlTarget *)g_hash_table_lookup(ctx->gif_dl_targets, &key);
    if (!v) return false;
    if (out_token) *out_token = v->target_token;
    if (out_gen) *out_gen = v->show_gen;
    g_hash_table_remove(ctx->gif_dl_targets, &key);
    return true;
}

static void gif_download_job_free(GifDownloadJob *j) {
    if (!j) return;
    if (j->msg) g_object_unref(j->msg);
    if (j->parent_cancel) g_object_unref(j->parent_cancel);
    if (j->fallback_tex) g_object_unref(j->fallback_tex);
    g_free(j->tmp_path);
    g_free(j->url);
    g_free(j->title);
    g_free(j->cat);
    g_free(j->tags);
    g_free(j);
}

static bool file_has_valid_gif_header(const char *path) {
    if (!path || !*path) return false;
    FILE *fp = g_fopen(path, "rb");
    if (!fp) return false;
    uint8_t hdr[10];
    size_t n = fread(hdr, 1, sizeof(hdr), fp);
    fclose(fp);
    if (n < 10) return false;
    uint64_t lo = 0;
    for (int i = 0; i < 8; i++) lo |= ((uint64_t)hdr[i]) << (i * 8);
    uint64_t hi = (uint64_t)hdr[8] | ((uint64_t)hdr[9] << 8);
    return emocon_blood_valid_gif_header(lo, hi) != 0;
}

static void gif_download_handle_failure(GifDownloadJob *job, const char *err_msg) {
    if (!job || !job->ctx || !job->ctx->running) return;
    /* Clear dedup cache on failure so the user can retry immediately */
    if (job->ctx->last_auto_gif_url && job->url && strcmp(job->ctx->last_auto_gif_url, job->url) == 0) {
        g_clear_pointer(&job->ctx->last_auto_gif_url, g_free);
    }
    if (job->fallback_tex && job->ctx->clipboard_enabled) {
        emocon_save_clipboard_texture(job->ctx, job->fallback_tex);
        if (job->ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(job->ctx->footer_label), "GIF link unavailable — saved image to Clipboard");
        }
    } else if (job->ctx->footer_label && err_msg) {
        gtk_label_set_text(GTK_LABEL(job->ctx->footer_label), err_msg);
    }
}

static void on_gif_url_copied(bool ok, bool oversize, gsize written, gpointer data) {
    GifDownloadJob *job = (GifDownloadJob *)data;
    bool alive = !(job->parent_cancel && g_cancellable_is_cancelled(job->parent_cancel))
        && job->ctx && job->ctx->running;
    if (!alive) {
        if (job->tmp_path) g_unlink(job->tmp_path);
        gif_download_job_free(job);
        return;
    }
    if (!ok || written < 14 || !file_has_valid_gif_header(job->tmp_path)) {
        if (job->tmp_path) g_unlink(job->tmp_path);
        const char *msg = oversize
            ? "GIF download rejected (>25 MB)"
            : (ok && written >= 14 ? "URL did not return a valid GIF" : "GIF download failed — check URL");
        gif_download_handle_failure(job, msg);
        gif_download_job_free(job);
        return;
    }
    char *ep = emocon_escape_tsv(job->tmp_path);
    char *et = emocon_escape_tsv(job->title ? job->title : "");
    char *ec = emocon_escape_tsv((job->cat && *job->cat) ? job->cat : "Reactions");
    char *eg = emocon_escape_tsv(job->tags ? job->tags : "");
    char *eu = emocon_escape_tsv(job->url ? job->url : "");
    /* Only paste if the picker stayed open in the same show cycle; if the user hid or
     * dismissed Emocon while the download was in flight, still save to Vault without pasting! */
    bool can_deliver = job->auto_deliver
        && job->ctx->win && gtk_widget_get_visible(job->ctx->win)
        && job->deliver_gen == job->ctx->show_generation;
    if (can_deliver) {
        uint64_t dl_req_id = emocon_gif_stash_dl_target(job->ctx, job->target_token, job->deliver_gen);
        /* Place mandatory dl_req_id FIRST and reject oversized commands before queuing so
         * transport truncation can NEVER strip dl_req_id and convert tracked delivery to untracked! */
        char *cmd = g_strdup_printf("GIF_IMPORT_AND_PICK\t%" PRIu64 "\t%d\t1\t%s\t%s\t%s\t%s\t%s",
            dl_req_id, job->should_close ? 1 : 0, ep, et, ec, eg, eu);
        if (strlen(cmd) >= 65000) {
            emocon_gif_take_dl_target(job->ctx, dl_req_id, NULL, NULL);
            if (job->tmp_path) g_unlink(job->tmp_path);
            gif_download_handle_failure(job, "GIF metadata too large to import");
        } else {
            emocon_queue_cmd(job->ctx, cmd);
        }
        g_free(cmd);
    } else if (job->pin_on_save) {
        emocon_queue_cmdf(job->ctx, "GIF_IMPORT_PIN\t%s\t%s\t%s\t%s\t%s\t1",
            ep, et, ec, eg, eu);
    } else if (job->fallback_tex) {
        uint64_t fb_seq = emocon_stash_clip_fallback(job->ctx, job->fallback_tex);
        emocon_queue_cmdf(job->ctx, "GIF_IMPORT\t%s\t%s\t%s\t%s\t%s\t1\t%" PRIu64,
            ep, et, ec, eg, eu, fb_seq);
    } else {
        emocon_queue_cmdf(job->ctx, "GIF_IMPORT\t%s\t%s\t%s\t%s\t%s\t1", ep, et, ec, eg, eu);
    }
    g_free(ep); g_free(et); g_free(ec); g_free(eg); g_free(eu);
    if (!can_deliver && strcmp(job->ctx->page, "gifs") == 0) {
        emocon_request_chips(job->ctx, "gifs");
        if (strcmp(job->ctx->active_cat, "Online") != 0) {
            emocon_request_view(job->ctx, false);
        }
    }
    gif_download_job_free(job);
}

static void on_gif_url_sent(GObject *src, GAsyncResult *res, gpointer data) {
    GifDownloadJob *job = (GifDownloadJob *)data;
    GError *err = NULL;
    GInputStream *is = soup_session_send_finish(SOUP_SESSION(src), res, &err);
    bool alive = !(job->parent_cancel && g_cancellable_is_cancelled(job->parent_cancel))
        && job->ctx && job->ctx->running;
    if (err || !is || !alive) {
        if (alive && !(err && g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED))) {
            gif_download_handle_failure(job, "GIF download failed — check URL");
        }
        if (err) g_error_free(err);
        if (is) g_object_unref(is);
        gif_download_job_free(job);
        return;
    }
    guint status = soup_message_get_status(job->msg);
    SoupMessageHeaders *hdrs = soup_message_get_response_headers(job->msg);
    goffset clen = hdrs ? soup_message_headers_get_content_length(hdrs) : 0;
    if (status < 200 || status >= 300 || clen > (goffset)EMOCON_MAX_GIF_DL_BYTES) {
        gif_download_handle_failure(job,
            clen > (goffset)EMOCON_MAX_GIF_DL_BYTES ? "GIF download rejected (>25 MB)" : "Download rejected (HTTP error)");
        g_object_unref(is);
        gif_download_job_free(job);
        return;
    }

    char *dir = gif_data_dir_path(job->ctx);
    g_mkdir_with_parents(dir, 0700);
    job->ctx->gif_dl_seq++;
    char fname[64];
    snprintf(fname, sizeof(fname), ".dl-%lu-%lu.tmp", emocon_current_pid(), (unsigned long)job->ctx->gif_dl_seq);
    job->tmp_path = g_build_filename(dir, fname, NULL);
    g_free(dir);

    emocon_stream_copy_bounded_async(
        is, job->tmp_path, EMOCON_MAX_GIF_DL_BYTES,
        job->parent_cancel, on_gif_url_copied, job);
    g_object_unref(is);
}

static void gif_download_start(
    AppCtx *ctx, const char *url, const char *title, const char *cat, const char *tags,
    GdkTexture *fallback_tex, bool auto_deliver, bool should_close, bool pin_on_save)
{
    if (!ctx || !url || !*url) {
        if (fallback_tex && ctx && ctx->running && ctx->clipboard_enabled) {
            emocon_save_clipboard_texture(ctx, fallback_tex);
        }
        return;
    }
    char *clean_url = g_strstrip(g_strdup(url));
    bool url_ctrl_bad = false;
    for (const unsigned char *p = (const unsigned char *)clean_url; *p; p++) {
        if (*p <= 32) { url_ctrl_bad = true; break; }
    }
    if (url_ctrl_bad || !(g_str_has_prefix(clean_url, "https://") || g_str_has_prefix(clean_url, "http://"))) {
        g_free(clean_url);
        if (fallback_tex && ctx->running && ctx->clipboard_enabled) {
            emocon_save_clipboard_texture(ctx, fallback_tex);
        } else if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), "Enter an http:// or https:// .gif URL");
        }
        return;
    }
    SoupSession *sess = get_soup_session(ctx);
    SoupMessage *msg = soup_message_new("GET", clean_url);
    if (!sess || !msg) {
        g_free(clean_url);
        if (msg) g_object_unref(msg);
        if (fallback_tex && ctx->running && ctx->clipboard_enabled) {
            emocon_save_clipboard_texture(ctx, fallback_tex);
        }
        return;
    }
    if (!ctx->gif_cancellable) ctx->gif_cancellable = g_cancellable_new();
    GifDownloadJob *job = g_new0(GifDownloadJob, 1);
    job->ctx = ctx;
    job->msg = msg; /* takes ref */
    job->parent_cancel = g_object_ref(ctx->gif_cancellable);
    job->fallback_tex = fallback_tex ? g_object_ref(fallback_tex) : NULL;
    job->url = clean_url;
    job->title = g_strdup(title ? title : "");
    job->cat = g_strdup(cat ? cat : "Reactions");
    job->tags = g_strdup(tags ? tags : "");
    job->auto_deliver = auto_deliver;
    job->should_close = should_close;
    job->pin_on_save = pin_on_save;
    job->deliver_gen = ctx->show_generation;
    /* Capture immutable destination RIGHT when the user picks an online GIF (BEFORE network download!).
     * Across ALL platforms (Wayland, X11, macOS), an unavailable/untracked pick-time destination (0)
     * becomes EMOCON_TARGET_INVALID so delayed online completion falls back to manual clipboard
     * rather than blindly committing into whatever window took focus during the download! */
    job->target_token = auto_deliver ? emocon_bridge_capture_online_target() : 0;
    if (ctx->footer_label) {
        gtk_label_set_text(GTK_LABEL(ctx->footer_label),
            auto_deliver ? "Saving to vault & placing GIF…"
            : (pin_on_save ? "Saving & pinning GIF…" : "Downloading GIF into vault…"));
    }
    soup_session_send_async(sess, msg, G_PRIORITY_DEFAULT, job->parent_cancel, on_gif_url_sent, job);
}

void emocon_gif_download_url_with_fallback(
    AppCtx *ctx, const char *url, const char *title, const char *cat, const char *tags, GdkTexture *fallback_tex)
{
    gif_download_start(ctx, url, title, cat, tags, fallback_tex, false, false, false);
}

void emocon_gif_download_and_deliver_url(
    AppCtx *ctx, const char *url, const char *title, const char *cat, const char *tags, bool should_close)
{
    gif_download_start(ctx, url, title, cat, tags, NULL, true, should_close, false);
}

void emocon_gif_download_and_pin_url(
    AppCtx *ctx, const char *url, const char *title, const char *cat, const char *tags)
{
    gif_download_start(ctx, url, title, cat, tags, NULL, false, false, true);
}

void emocon_gif_download_url(AppCtx *ctx, const char *url, const char *title, const char *cat, const char *tags) {
    gif_download_start(ctx, url, title, cat, tags, NULL, false, false, false);
}

/* ---- Optional Online Provider Search (KLIPY v2 / GIPHY v1; Blood owns cache & JSON parsing) ---- */

#define EMOCON_ONLINE_DEBOUNCE_MS 350U

void emocon_gif_reset_online_view(AppCtx *ctx) {
    if (!ctx) return;
    if (ctx->gif_online_debounce_id) {
        g_source_remove(ctx->gif_online_debounce_id);
        ctx->gif_online_debounce_id = 0;
    }
    if (ctx->gif_search_cancellable) {
        g_cancellable_cancel(ctx->gif_search_cancellable);
        g_clear_object(&ctx->gif_search_cancellable);
    }
    if (ctx->gif_thumb_cancellable) {
        g_cancellable_cancel(ctx->gif_thumb_cancellable);
        g_clear_object(&ctx->gif_thumb_cancellable);
    }
    ctx->gif_search_seq++;
    ctx->gif_online_box = NULL;
    ctx->gif_online_masonry = NULL;
    ctx->gif_load_more_btn = NULL;
    ctx->gif_online_ncols = 0;
    ctx->gif_online_loading_more = false;
    ctx->gif_online_search_deferred = false;
    g_clear_pointer(&ctx->gif_online_next_cursor, g_free);
    if (ctx->gif_online_seen_ids) g_hash_table_remove_all(ctx->gif_online_seen_ids);
}

typedef struct {
    AppCtx *ctx;
    SoupMessage *msg;
    GCancellable *cancel;
    char *provider;
    char *json_path;
    char *query;
    char *cursor;
    uint64_t search_seq;
    uint64_t cache_gen;
    bool append;
} GifSearchJob;

static void gif_search_job_free(GifSearchJob *j) {
    if (!j) return;
    if (j->msg) g_object_unref(j->msg);
    if (j->cancel) g_object_unref(j->cancel);
    g_free(j->provider);
    g_free(j->json_path);
    g_free(j->query);
    g_free(j->cursor);
    g_free(j);
}

static void set_online_box_message(AppCtx *ctx, const char *msg) {
    if (!ctx || !ctx->gif_online_box) return;
    emocon_clear_nav_cells(ctx);
    emocon_gif_clear_online_slots(ctx);
    emocon_clear_box(ctx->gif_online_box);
    ctx->gif_online_masonry = NULL;
    ctx->gif_load_more_btn = NULL;
    ctx->gif_online_ncols = 0;
    ctx->gif_online_loading_more = false;
    ctx->gif_online_search_deferred = false;
    g_clear_pointer(&ctx->gif_online_next_cursor, g_free);
    GtkWidget *lbl = gtk_label_new(msg ? msg : "No online GIFs found");
    gtk_widget_add_css_class(lbl, "emocon-gif-empty");
    gtk_label_set_wrap(GTK_LABEL(lbl), TRUE);
    gtk_box_append(GTK_BOX(ctx->gif_online_box), lbl);
    emocon_rebuild_nav_cells(ctx, 0);
}

static void handle_online_search_error(AppCtx *ctx, bool append, const char *msg) {
    if (!ctx || !ctx->running) return;
    if (append) {
        ctx->gif_online_loading_more = false;
        if (ctx->gif_load_more_btn && GTK_IS_BUTTON(ctx->gif_load_more_btn)) {
            gtk_button_set_label(GTK_BUTTON(ctx->gif_load_more_btn), "Retry load more");
            gtk_widget_set_sensitive(ctx->gif_load_more_btn, TRUE);
        }
        if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg ? msg : "Failed to load more GIFs");
        }
    } else {
        set_online_box_message(ctx, msg);
        if (ctx->footer_label) {
            gtk_label_set_text(GTK_LABEL(ctx->footer_label), msg ? msg : "Online GIF search failed");
        }
    }
}

static void on_gif_search_copied(bool ok, bool oversize, gsize written, gpointer data) {
    (void)oversize;
    GifSearchJob *job = (GifSearchJob *)data;
    bool alive = !(job->cancel && g_cancellable_is_cancelled(job->cancel))
        && job->ctx && job->ctx->running
        && job->search_seq == job->ctx->gif_search_seq;
    if (alive && ok && written > 0) {
        char *ep = emocon_escape_tsv(job->json_path ? job->json_path : "");
        char *eq = emocon_escape_tsv(job->query ? job->query : "");
        char *ec = emocon_escape_tsv(job->cursor ? job->cursor : "");
        emocon_queue_cmdf(job->ctx, "GIF_ONLINE_PARSE\t%s\t%s\t%" PRIu64 "\t%d\t%s\t%s\t%" PRIu64,
            job->provider, ep, job->search_seq, job->append ? 1 : 0, eq, ec, job->cache_gen);
        g_free(ep);
        g_free(eq);
        g_free(ec);
    } else {
        if (job->json_path) g_unlink(job->json_path);
        if (alive) {
            const char *pname = (job->provider && strcmp(job->provider, "giphy") == 0) ? "GIPHY" : "KLIPY";
            char emsg[128];
            snprintf(emsg, sizeof(emsg), "Couldn't reach %s. Your saved GIFs are still available.", pname);
            handle_online_search_error(job->ctx, job->append, emsg);
        }
    }
    gif_search_job_free(job);
}

static void on_gif_search_sent(GObject *src, GAsyncResult *res, gpointer data) {
    GifSearchJob *job = (GifSearchJob *)data;
    GError *err = NULL;
    GInputStream *is = soup_session_send_finish(SOUP_SESSION(src), res, &err);
    bool alive = !(job->cancel && g_cancellable_is_cancelled(job->cancel))
        && job->ctx && job->ctx->running
        && job->search_seq == job->ctx->gif_search_seq;
    guint status = job->msg ? soup_message_get_status(job->msg) : 0;
    if (err || !is || !alive || status != 200) {
        if (alive && !(err && g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED))) {
            const char *pname = (job->provider && strcmp(job->provider, "giphy") == 0) ? "GIPHY" : "KLIPY";
            char msg[160];
            if (status == 401 || status == 403) {
                snprintf(msg, sizeof(msg), "%s rejected this API key (HTTP %u). Check Settings → GIFs & Clips.", pname, status);
            } else if (status == 429) {
                snprintf(msg, sizeof(msg), "%s rate limit reached (HTTP 429). Your saved GIFs are still available.", pname);
            } else {
                snprintf(msg, sizeof(msg), "Couldn't reach %s. Your saved GIFs are still available.", pname);
            }
            handle_online_search_error(job->ctx, job->append, msg);
        }
        if (err) g_error_free(err);
        if (is) g_object_unref(is);
        gif_search_job_free(job);
        return;
    }
    char *cdir = gif_cache_dir_path(job->ctx);
    g_mkdir_with_parents(cdir, 0700);
    job->ctx->gif_dl_seq++;
    char fn[64];
    snprintf(fn, sizeof(fn), ".search-%lu-%lu.json", emocon_current_pid(), (unsigned long)job->ctx->gif_dl_seq);
    job->json_path = g_build_filename(cdir, fn, NULL);
    g_free(cdir);

    emocon_stream_copy_bounded_async(
        is, job->json_path, EMOCON_MAX_META_DL_BYTES,
        job->cancel, on_gif_search_copied, job);
    g_object_unref(is);
}

void emocon_gif_http_search(
    AppCtx *ctx, const char *provider, uint64_t seq, bool append,
    const char *url, const char *query, const char *cursor, uint64_t cache_gen)
{
    if (!ctx || !url || !*url || !ctx->gif_online_box) return;
    if (seq != 0 && seq != ctx->gif_search_seq) return;
    if (ctx->gif_search_cancellable) {
        g_cancellable_cancel(ctx->gif_search_cancellable);
        g_object_unref(ctx->gif_search_cancellable);
    }
    ctx->gif_search_cancellable = g_cancellable_new();
    SoupSession *sess = get_soup_session(ctx);
    SoupMessage *msg = soup_message_new("GET", url);
    if (!sess || !msg) {
        if (msg) g_object_unref(msg);
        return;
    }
    GifSearchJob *job = g_new0(GifSearchJob, 1);
    job->ctx = ctx;
    job->msg = msg;
    job->cancel = g_object_ref(ctx->gif_search_cancellable);
    job->provider = g_strdup(provider ? provider : "klipy");
    job->query = g_strdup(query ? query : "");
    job->cursor = g_strdup(cursor ? cursor : "");
    job->search_seq = (seq != 0) ? seq : ctx->gif_search_seq;
    job->cache_gen = cache_gen;
    job->append = append;
    soup_session_send_async(sess, msg, G_PRIORITY_DEFAULT, job->cancel, on_gif_search_sent, job);
}

static void render_online_results(AppCtx *ctx, char *buf);

static gboolean gif_online_debounce_cb(gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx) return G_SOURCE_REMOVE;
    ctx->gif_online_debounce_id = 0;
    if (!ctx->running || !ctx->win || !gtk_widget_get_visible(ctx->win)
        || !ctx->gif_online_box || strcmp(ctx->page, "gifs") != 0) {
        return G_SOURCE_REMOVE;
    }
    char *eq = emocon_escape_tsv(ctx->gif_online_query ? ctx->gif_online_query : "");
    emocon_queue_cmdf(ctx, "GIF_ONLINE_QUERY\t%s\t\t%lu\t0", eq, (unsigned long)ctx->gif_search_seq);
    g_free(eq);
    return G_SOURCE_REMOVE;
}

void emocon_gif_schedule_online_query(AppCtx *ctx, const char *query) {
    if (!ctx || !ctx->gif_online_box) return;
    if (ctx->gif_online_debounce_id) {
        g_source_remove(ctx->gif_online_debounce_id);
        ctx->gif_online_debounce_id = 0;
    }
    if (ctx->gif_search_cancellable) {
        g_cancellable_cancel(ctx->gif_search_cancellable);
        g_clear_object(&ctx->gif_search_cancellable);
    }
    if (ctx->gif_thumb_cancellable) {
        g_cancellable_cancel(ctx->gif_thumb_cancellable);
        g_clear_object(&ctx->gif_thumb_cancellable);
    }
    ctx->gif_search_seq++;
    ctx->gif_online_loading_more = false;
    ctx->gif_online_search_deferred = false;
    g_clear_pointer(&ctx->gif_online_next_cursor, g_free);
    g_free(ctx->gif_online_query);
    ctx->gif_online_query = g_strstrip(g_strdup(query ? query : ""));

    if (!ctx->gif_online_query[0]) {
        /* Initial Trending/Featured load: Blood checks cache first, else fires HTTP search */
        emocon_queue_cmdf(ctx, "GIF_ONLINE_QUERY\t\t\t%lu\t0", (unsigned long)ctx->gif_search_seq);
    } else {
        /* Probe Blood's cache immediately (0ms); only spend an API call if debounce completes */
        char *eq = emocon_escape_tsv(ctx->gif_online_query);
        emocon_queue_cmdf(ctx, "GIF_ONLINE_CACHE_GET\t%s\t\t%lu\t0", eq, (unsigned long)ctx->gif_search_seq);
        g_free(eq);
        ctx->gif_online_debounce_id = g_timeout_add(EMOCON_ONLINE_DEBOUNCE_MS, gif_online_debounce_cb, ctx);
    }
}

static void on_gif_load_more_clicked(GtkButton *btn, gpointer data) {
    AppCtx *ctx = (AppCtx *)data;
    if (!ctx || !ctx->running || !ctx->gif_online_box || ctx->gif_online_loading_more) return;
    if (!ctx->gif_online_next_cursor || !ctx->gif_online_next_cursor[0]) return;
    ctx->gif_online_loading_more = true;
    gtk_button_set_label(btn, "Loading more…");
    gtk_widget_set_sensitive(GTK_WIDGET(btn), FALSE);
    ctx->gif_search_seq++;

    const char *q = ctx->gif_online_query ? ctx->gif_online_query : "";
    char *eq = emocon_escape_tsv(q);
    char *ec = emocon_escape_tsv(ctx->gif_online_next_cursor);
    emocon_queue_cmdf(ctx, "GIF_ONLINE_QUERY\t%s\t%s\t%lu\t1", eq, ec, (unsigned long)ctx->gif_search_seq);
    g_free(eq);
    g_free(ec);
}

typedef struct {
    AppCtx *ctx;
    char *title;
    char *gif_url;
    char *tags;
} OnlineHitData;

static void online_hit_free(gpointer p, GClosure *c) {
    (void)c;
    OnlineHitData *d = (OnlineHitData *)p;
    if (d) {
        g_free(d->title);
        g_free(d->gif_url);
        g_free(d->tags);
        g_free(d);
    }
}

static void on_online_hit_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    OnlineHitData *d = (OnlineHitData *)data;
    if (!d || !d->ctx || !d->gif_url) return;
    bool shift = false;
    GdkDisplay *disp = gdk_display_get_default();
    if (disp) {
        GdkSeat *seat = gdk_display_get_default_seat(disp);
        GdkDevice *kb = seat ? gdk_seat_get_keyboard(seat) : NULL;
        if (kb && (gdk_device_get_modifier_state(kb) & GDK_SHIFT_MASK)) shift = true;
    }
    char tbuf[384];
    if (d->tags && d->tags[0] && d->ctx->query[0]) {
        snprintf(tbuf, sizeof(tbuf), "%s, %s, online", d->tags, d->ctx->query);
    } else if (d->ctx->query[0]) {
        snprintf(tbuf, sizeof(tbuf), "%s, online", d->ctx->query);
    } else if (d->tags && d->tags[0]) {
        snprintf(tbuf, sizeof(tbuf), "%s, online", d->tags);
    } else {
        snprintf(tbuf, sizeof(tbuf), "online");
    }
    bool should_close = emocon_blood_should_close_pick(
        d->ctx->close_on_pick ? 1 : 0,
        d->ctx->close_on_enter ? 1 : 0,
        0,
        shift ? 1 : 0) != 0;
    emocon_gif_download_and_deliver_url(d->ctx, d->gif_url, d->title, "Reactions", tbuf, should_close);
}

typedef struct {
    AppCtx *ctx;
    GtkWidget *pic;
    GtkWidget *card;
    SoupMessage *msg;
    GCancellable *cancel;
    char *tmp_path;
    char *cache_path;
    int img_w;
    int img_h;
} ThumbFetchJob;

static void thumb_fetch_job_free(ThumbFetchJob *j) {
    if (!j) return;
    if (j->pic) g_object_unref(j->pic);
    if (j->card) g_object_unref(j->card);
    if (j->msg) g_object_unref(j->msg);
    if (j->cancel) g_object_unref(j->cancel);
    g_free(j->tmp_path);
    g_free(j->cache_path);
    g_free(j);
}

static void on_thumb_copied(bool ok, bool oversize, gsize written, gpointer data) {
    (void)oversize;
    ThumbFetchJob *job = (ThumbFetchJob *)data;
    bool alive = !(job->cancel && g_cancellable_is_cancelled(job->cancel))
        && job->ctx && job->ctx->running;
    if (alive && ok && written >= 14 && job->tmp_path && job->cache_path) {
        bool ready = (g_rename(job->tmp_path, job->cache_path) == 0);
        if (!ready) {
            g_unlink(job->tmp_path);
            ready = g_file_test(job->cache_path, G_FILE_TEST_EXISTS);
        }
        if (ready && GTK_IS_PICTURE(job->pic) && gtk_widget_get_parent(job->card) != NULL) {
            EmoconGifPaintable *p = gif_paintable_new_lazy(job->cache_path, job->img_w, job->img_h);
            if (p) {
                gtk_picture_set_paintable(GTK_PICTURE(job->pic), GDK_PAINTABLE(p));
                gif_slot_attach(job->ctx, job->card, p, true);
                emocon_gif_sync_playback(job->ctx);
            }
        }
    } else if (job->tmp_path) {
        g_unlink(job->tmp_path);
    }
    thumb_fetch_job_free(job);
}

static void on_thumb_sent(GObject *src, GAsyncResult *res, gpointer data) {
    ThumbFetchJob *job = (ThumbFetchJob *)data;
    GError *err = NULL;
    GInputStream *is = soup_session_send_finish(SOUP_SESSION(src), res, &err);
    bool alive = !(job->cancel && g_cancellable_is_cancelled(job->cancel))
        && job->ctx && job->ctx->running;
    if (err || !is || !alive || soup_message_get_status(job->msg) != 200) {
        if (err) g_error_free(err);
        if (is) g_object_unref(is);
        thumb_fetch_job_free(job);
        return;
    }
    emocon_stream_copy_bounded_async(
        is, job->tmp_path, EMOCON_MAX_META_DL_BYTES,
        job->cancel, on_thumb_copied, job);
    g_object_unref(is);
}

static void render_online_results(AppCtx *ctx, char *buf) {
    if (!ctx || !ctx->gif_online_box || !buf) return;

    bool append = false;
    uint64_t resp_seq = 0;
    char *next_cursor = NULL;
    char *body = buf;

    if (buf[0] == 'M' && buf[1] == '\t') {
        char *nl = strchr(buf, '\n');
        char *hdr = nl ? g_strndup(buf + 2, (gsize)(nl - (buf + 2))) : g_strdup(buf + 2);
        body = nl ? (nl + 1) : (buf + strlen(buf));
        char *mf[3] = { NULL, NULL, NULL };
        char *mp = hdr;
        int mi = 0;
        while (mi < 3 && mp) {
            mf[mi++] = mp;
            char *tb = strchr(mp, '\t');
            if (tb) { *tb = '\0'; mp = tb + 1; }
            else mp = NULL;
        }
        if (mi >= 1 && mf[0]) resp_seq = (uint64_t)strtoull(mf[0], NULL, 10);
        if (mi >= 2 && mf[1]) append = (mf[1][0] == '1');
        if (mi >= 3 && mf[2] && mf[2][0]) next_cursor = emocon_unescape_tsv(mf[2]);
        g_free(hdr);

        if (resp_seq != 0 && resp_seq != ctx->gif_search_seq) {
            g_free(next_cursor);
            return;
        }
    }

    /* If Blood satisfied this query immediately from cache, cancel any pending debounce HTTP timer */
    if (ctx->gif_online_debounce_id) {
        g_source_remove(ctx->gif_online_debounce_id);
        ctx->gif_online_debounce_id = 0;
    }

    int cols = ctx->gif_cols >= 2 ? ctx->gif_cols : 2;
    if (cols > 8) cols = 8;
    int col_w = (ctx->panel_w - 28 - (cols - 1) * 6) / cols;
    if (col_w < 100) col_w = 150;

    if (!append || !ctx->gif_online_masonry || ctx->gif_online_ncols <= 0) {
        append = false;
        emocon_clear_nav_cells(ctx);
        emocon_gif_clear_online_slots(ctx);
        emocon_clear_box(ctx->gif_online_box);
        ctx->gif_load_more_btn = NULL;
        if (ctx->gif_thumb_cancellable) {
            g_cancellable_cancel(ctx->gif_thumb_cancellable);
            g_clear_object(&ctx->gif_thumb_cancellable);
        }
        ctx->gif_thumb_cancellable = g_cancellable_new();
        if (!ctx->gif_online_seen_ids) {
            ctx->gif_online_seen_ids = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
        } else {
            g_hash_table_remove_all(ctx->gif_online_seen_ids);
        }

        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
        gtk_widget_set_margin_start(row, 14);
        gtk_widget_set_margin_end(row, 14);
        ctx->gif_online_masonry = row;
        ctx->gif_online_ncols = cols;
        for (int i = 0; i < cols; i++) {
            ctx->gif_online_cols[i] = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
            ctx->gif_online_col_h[i] = 0;
            gtk_box_append(GTK_BOX(row), ctx->gif_online_cols[i]);
        }
        gtk_box_append(GTK_BOX(ctx->gif_online_box), row);
    } else {
        cols = ctx->gif_online_ncols;
        col_w = (ctx->panel_w - 28 - (cols - 1) * 6) / cols;
        if (col_w < 100) col_w = 150;
        if (ctx->gif_load_more_btn) {
            gtk_box_remove(GTK_BOX(ctx->gif_online_box), ctx->gif_load_more_btn);
            ctx->gif_load_more_btn = NULL;
        }
        if (!ctx->gif_thumb_cancellable) ctx->gif_thumb_cancellable = g_cancellable_new();
        if (!ctx->gif_online_seen_ids) {
            ctx->gif_online_seen_ids = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
        }
    }

    char *cdir = gif_cache_dir_path(ctx);
    char *tdir = g_build_filename(cdir, "thumbs", NULL);
    g_mkdir_with_parents(tdir, 0700);
    SoupSession *sess = get_soup_session(ctx);

    GtkWidget *prev_sel_widget = NULL;
    if (append && ctx->nav_cells && ctx->sel_idx >= 0 && ctx->sel_idx < (int)ctx->nav_cells->len) {
        prev_sel_widget = GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, ctx->sel_idx));
    }

    char *sp = NULL;
    int raw_hits = 0;
    int added = 0;
    for (char *line = strtok_r(body, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
        if (!(line[0] == 'R' && line[1] == '\t')) continue;
        char *f[8];
        char *p = line + 2;
        int fi = 0;
        while (fi < 8 && p) {
            f[fi++] = p;
            char *tab = strchr(p, '\t');
            if (tab) { *tab = '\0'; p = tab + 1; }
            else p = NULL;
        }
        if (fi < 8) continue;
        raw_hits++;
        char *id = emocon_unescape_tsv(f[0]);
        if (id && id[0] && g_hash_table_contains(ctx->gif_online_seen_ids, id)) {
            g_free(id);
            continue;
        }
        if (id && id[0]) {
            g_hash_table_add(ctx->gif_online_seen_ids, g_strdup(id));
        }
        added++;
        char *title = emocon_unescape_tsv(f[1]);
        char *prev_url = emocon_unescape_tsv(f[2]);
        char *gif_url = emocon_unescape_tsv(f[3]);
        int w = atoi(f[4]);
        int h = atoi(f[5]);
        char *tags = emocon_unescape_tsv(f[7]);

        int best_c = 0;
        for (int i = 1; i < cols; i++) {
            if (ctx->gif_online_col_h[i] < ctx->gif_online_col_h[best_c]) best_c = i;
        }
        int th = (int)emocon_blood_gif_tile_h((uint64_t)col_w, (uint64_t)(w > 0 ? w : 160), (uint64_t)(h > 0 ? h : 100));

        GtkWidget *btn = gtk_button_new();
        gtk_widget_add_css_class(btn, "emocon-gif-card");
        gtk_widget_set_can_focus(btn, FALSE);
        gtk_widget_set_overflow(btn, GTK_OVERFLOW_HIDDEN);

        GtkWidget *pic = gtk_picture_new();
        gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
        gtk_picture_set_can_shrink(GTK_PICTURE(pic), TRUE);
        gtk_widget_add_css_class(pic, "emocon-gif-thumb");
        gtk_widget_set_size_request(pic, 0, th);
        gtk_widget_set_hexpand(pic, TRUE);
        gtk_widget_set_overflow(pic, GTK_OVERFLOW_HIDDEN);
        gtk_button_set_child(GTK_BUTTON(btn), pic);

        /* Wire both click AND keyboard navigation (Ctrl+Arrows + Enter -> save & paste) */
        emocon_attach_cell_data(ctx, btn, "gif_online", title[0] ? title : "GIF", gif_url, tags);
        OnlineHitData *od = g_new0(OnlineHitData, 1);
        od->ctx = ctx;
        od->title = g_strdup(title);
        od->gif_url = g_strdup(gif_url);
        od->tags = g_strdup(tags);
        g_signal_connect_data(btn, "clicked", G_CALLBACK(on_online_hit_clicked), od, online_hit_free, 0);
        gtk_box_append(GTK_BOX(ctx->gif_online_cols[best_c]), btn);
        ctx->gif_online_col_h[best_c] += th + 8;

        if (sess && prev_url && (g_str_has_prefix(prev_url, "https://") || g_str_has_prefix(prev_url, "http://"))) {
            char *clean_fn = g_strdup_printf("emocon_thumb_%s.gif", id);
            for (char *q = clean_fn; *q; q++) {
                if (!g_ascii_isalnum(*q) && *q != '.' && *q != '-' && *q != '_') *q = '_';
            }
            char *cp = g_build_filename(tdir, clean_fn, NULL);
            g_free(clean_fn);
            if (g_file_test(cp, G_FILE_TEST_EXISTS)) {
                EmoconGifPaintable *gp = gif_paintable_new_lazy(cp, w > 0 ? w : 160, h > 0 ? h : 100);
                if (gp) {
                    gtk_picture_set_paintable(GTK_PICTURE(pic), GDK_PAINTABLE(gp));
                    gif_slot_attach(ctx, btn, gp, true);
                }
                g_free(cp);
            } else {
                SoupMessage *msg = soup_message_new("GET", prev_url);
                if (msg) {
                    ctx->gif_dl_seq++;
                    char tfn[64];
                    snprintf(tfn, sizeof(tfn), ".tmp-%lu-%lu.gif", emocon_current_pid(), (unsigned long)ctx->gif_dl_seq);
                    ThumbFetchJob *tj = g_new0(ThumbFetchJob, 1);
                    tj->ctx = ctx;
                    tj->pic = g_object_ref(pic);
                    tj->card = g_object_ref(btn);
                    tj->msg = msg;
                    tj->cancel = g_object_ref(ctx->gif_thumb_cancellable);
                    tj->tmp_path = g_build_filename(tdir, tfn, NULL);
                    tj->cache_path = cp;
                    tj->img_w = w > 0 ? w : 160;
                    tj->img_h = h > 0 ? h : 100;
                    soup_session_send_async(sess, msg, G_PRIORITY_LOW, tj->cancel, on_thumb_sent, tj);
                } else {
                    g_free(cp);
                }
            }
        }
        g_free(id); g_free(title); g_free(prev_url); g_free(gif_url); g_free(tags);
    }
    g_free(tdir);
    g_free(cdir);

    ctx->gif_online_loading_more = false;
    bool cursor_advances = (raw_hits > 0 && next_cursor && next_cursor[0]
        && (!ctx->gif_online_next_cursor || strcmp(next_cursor, ctx->gif_online_next_cursor) != 0));
    g_free(ctx->gif_online_next_cursor);
    ctx->gif_online_next_cursor = cursor_advances ? g_strdup(next_cursor) : NULL;
    g_free(next_cursor);

    if (!append && added == 0) {
        set_online_box_message(ctx, "No online GIFs found for this search");
    } else if (ctx->gif_online_next_cursor && ctx->gif_online_next_cursor[0]) {
        GtkWidget *lm = gtk_button_new_with_label("Load more GIFs");
        gtk_widget_add_css_class(lm, "emocon-load-more");
        gtk_widget_set_can_focus(lm, FALSE);
        g_signal_connect(lm, "clicked", G_CALLBACK(on_gif_load_more_clicked), ctx);
        gtk_box_append(GTK_BOX(ctx->gif_online_box), lm);
        ctx->gif_load_more_btn = lm;
    }

    emocon_rebuild_nav_cells(ctx, 0);
    if (prev_sel_widget && ctx->nav_cells) {
        for (guint i = 0; i < ctx->nav_cells->len; i++) {
            if (GTK_WIDGET(g_ptr_array_index(ctx->nav_cells, i)) == prev_sel_widget) {
                emocon_select_nav_cell(ctx, (int)i, false);
                break;
            }
        }
    }
    emocon_gif_sync_playback(ctx);
}

void emocon_gif_apply_online_results(AppCtx *ctx, char *buf) {
    render_online_results(ctx, buf);
}

void emocon_gif_cleanup(AppCtx *ctx) {
    if (!ctx) return;
    clear_saved_clipboard(ctx);
    if (ctx->gif_online_debounce_id) {
        g_source_remove(ctx->gif_online_debounce_id);
        ctx->gif_online_debounce_id = 0;
    }
    if (ctx->gif_sync_retry_id) {
        g_source_remove(ctx->gif_sync_retry_id);
        ctx->gif_sync_retry_id = 0;
    }
    emocon_gif_invalidate_snapshot(ctx);
    g_clear_pointer(&ctx->last_auto_gif_url, g_free);
    g_clear_pointer(&ctx->gif_online_query, g_free);
    g_clear_pointer(&ctx->gif_online_next_cursor, g_free);
    if (ctx->gif_online_seen_ids) {
        g_hash_table_destroy(ctx->gif_online_seen_ids);
        ctx->gif_online_seen_ids = NULL;
    }
    if (ctx->gif_dl_targets) {
        g_hash_table_destroy(ctx->gif_dl_targets);
        ctx->gif_dl_targets = NULL;
    }
    if (ctx->gif_search_cancellable) {
        g_cancellable_cancel(ctx->gif_search_cancellable);
        g_clear_object(&ctx->gif_search_cancellable);
    }
    if (ctx->gif_thumb_cancellable) {
        g_cancellable_cancel(ctx->gif_thumb_cancellable);
        g_clear_object(&ctx->gif_thumb_cancellable);
    }
    if (ctx->gif_cancellable) {
        g_cancellable_cancel(ctx->gif_cancellable);
        g_clear_object(&ctx->gif_cancellable);
    }
    if (ctx->soup_session) {
        soup_session_abort(SOUP_SESSION(ctx->soup_session));
        g_object_unref(SOUP_SESSION(ctx->soup_session));
        ctx->soup_session = NULL;
    }
    if (ctx->gif_slots) {
        g_ptr_array_free(ctx->gif_slots, TRUE);
        ctx->gif_slots = NULL;
    }
    g_clear_pointer(&ctx->sheet_gif_url, g_free);
}
