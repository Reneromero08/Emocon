#ifndef EMOCON_INTERNAL_H
#define EMOCON_INTERNAL_H

#define EMOCON_MAX_CMD_BYTES (1024U * 1024U)

#include "emocon_ibus.h"
#include "emocon_x11.h"

#include <adwaita.h>
#ifdef __linux__
#include <gdk/x11/gdkx.h>
#elif defined(_WIN32)
#include <gdk/win32/gdkwin32.h>
#endif
#include <gtk/gtk.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef _WIN32
#define strtok_r strtok_s
#endif

#ifdef __APPLE__
#define EMOCON_PASTE_KEY "Cmd+V"
#else
#define EMOCON_PASTE_KEY "Ctrl+V"
#endif

extern uint64_t emocon_blood_grid_cols(uint64_t panel_w);
extern uint64_t emocon_blood_grid_cols_density(uint64_t panel_w, uint64_t density_code);
extern int64_t emocon_blood_place_x(
    uint64_t mode_code, int64_t saved_x, int64_t saved_y,
    int64_t ptr_x, int64_t ptr_y, int64_t mon_x, int64_t mon_y,
    int64_t mon_w, int64_t mon_h, int64_t win_w, int64_t win_h, int64_t margin);
extern int64_t emocon_blood_place_y(
    uint64_t mode_code, int64_t saved_x, int64_t saved_y,
    int64_t ptr_x, int64_t ptr_y, int64_t mon_x, int64_t mon_y,
    int64_t mon_w, int64_t mon_h, int64_t win_w, int64_t win_h, int64_t margin);
extern void emocon_blood_write_next_pos(int64_t x, int64_t y);
extern uint64_t emocon_blood_gif_cols(uint64_t panel_w);
extern uint64_t emocon_blood_gif_tile_h(uint64_t col_w, uint64_t img_w, uint64_t img_h);
extern uint64_t emocon_blood_valid_gif_header(uint64_t lo, uint64_t hi);
extern uint64_t emocon_blood_should_close_pick(uint64_t close_on_pick, uint64_t close_on_enter, uint64_t via_enter, uint64_t shift_held);
uint64_t emocon_host_exe_dir(uint8_t *out, size_t out_cap);
uint64_t emocon_host_acquire_instance_lock(const uint8_t *lock_path, size_t lock_path_len);
void emocon_host_release_instance_lock(void);
uint64_t emocon_host_reserve_dbus_instance(void);
uint64_t emocon_host_check_profile_conflicts(
    const uint8_t *cfg_dir, size_t cfg_dir_len,
    const uint8_t *legacy_lock_path, size_t legacy_lock_len);
uint64_t emocon_host_wait_lock_released(
    const uint8_t *lock_path, size_t lock_path_len, uint64_t timeout_ms);
void emocon_host_close(uint64_t handle);
uint64_t emocon_host_try_activate_existing(const uint8_t *arg, size_t arg_len);
uint64_t emocon_host_check_bridge_ready(void);
uint64_t emocon_host_check_ibus_ready(void);
uint64_t emocon_host_check_wayland_vk_ready(void);
uint64_t emocon_host_platform_id(void);

extern const char *EMOJI_CATS[6];

typedef struct {
    char *css_path;
    char *logo_path;
    char *initial_query;

    GtkWidget *win;
    GtkCssProvider *css_provider;
    GFileMonitor *css_monitor;
    GFileMonitor *edit_monitor;
    char *edit_path;
    char *edit_watch_key;
    bool edit_is_clip;
    guint64 edit_last_mtime;
    goffset edit_last_size;
    guint tick_id;
    guint sigusr1_id;
    guint sigusr2_id;
    GDBusConnection *dbus_bus;
    guint dbus_reg_id;
    guint dbus_owner_id;
    guint clip_fallback_timeout_id;
    bool clip_fallback_hold;
    bool ibus_fallback_triggered;
    bool waiting_ibus_quit;
    bool shutdown_clip_escalated;
    GString *shutdown_pending_text;
    GPtrArray *pending_deliver_jobs;
    guint edit_debounce_id;
    guint clip_suppress_id;
    guint post_paste_close_id;
    guint activate_map_id;
    guint reinforce_pos_id;
    guint remap_focus_id;
    uint64_t remap_show_gen;
    guint bg_trim_id;
    guint scroll_restore_idle_id;
    guint scroll_restore_timer_id;
    bool maint_done;
    guint gif_restore_clip_id;
    guint gif_close_after_id;
    guint gif_sync_idle_id;

    GtkWidget *tab_btns[5];
    GtkWidget *cat_bar;
    GtkWidget *cat_btns[6];
    GtkWidget *chip_bar;
    GtkWidget *chip_scroll;
    GtkWidget *chip_box;
    GtkWidget *snips_strip;
    GtkWidget *search_entry;
    GtkWidget *tone_bar;
    GtkWidget *tone_areas[6];
    GtkWidget *settings_tone_areas[6];
    GtkWidget *scroll;
    GtkWidget *content_box;
    GtkWidget *recents_box;
    GtkWidget *main_box;
    GHashTable *section_widgets;
    GHashTable *thumb_tex_cache;
    void *view_pump;
    guint view_pump_id;
    bool view_needs_reload;
    GPtrArray *nav_cells;
    int sel_idx;
    char *pending_select_val_id;

    /* Action Sheet */
    GtkWidget *sheet_revealer;
    GtkWidget *sheet_card;
    GtkWidget *sheet_pin_btn;
    bool sheet_pinned;
    GtkWidget *sheet_tags_entry;
    GtkWidget *sheet_add_text_entry;
    GtkWidget *sheet_add_tags_entry;
    GtkWidget *sheet_add_title_entry;
    GtkWidget *sheet_add_cat_entry;
    GtkWidget *sheet_add_body_view;
    GtkWidget *sheet_gif_url_entry;
    char sheet_kind[32];
    char *sheet_val_id;
    char *sheet_chars;
    char *sheet_hover;
    char *sheet_gif_url;
    /* Only a displayed preview owns quicklook_*. Pending reads are separate. */
    char pending_body_kind[32];
    bool pending_body_preview;
    char *snip_read_cmd; /* borrowed until the synchronous Blood dispatcher takes it */
    GCancellable *template_cancel;
    GCancellable *file_dialog_cancel;
    bool sheet_is_quicklook;
    bool sheet_is_template;
    char *template_pending_title;
    bool template_pending_should_close;
    bool template_pending_strip_md;
    bool template_pending_needs_clip;
    GPtrArray *template_var_names;
    GPtrArray *template_var_entries;
    char *quicklook_kind;
    char *quicklook_val_id;
    char *quicklook_body;

    /* Snips editor in the main stack */
    bool in_editor;
    bool editor_dirty;
    char *editor_initial_title;
    char *editor_initial_tags;
    char *editor_initial_cat;
    char *editor_initial_body;
    bool editor_mono;
    bool editor_confirm_discard;
    char *editor_orig_title; /* NULL or empty for a new note */
    char *editor_cat;
    GtkWidget *editor_box;
    GtkWidget *editor_title_lbl;
    GtkWidget *editor_title_entry;
    GtkWidget *editor_cat_box;
    GtkWidget *editor_cat_new_entry;
    GtkWidget *editor_tags_entry;
    GtkWidget *editor_body_view;
    GtkWidget *editor_stats_lbl;
    GtkWidget *editor_mono_btn;
    GtkWidget *editor_save_btn;
    GtkWidget *editor_back_btn;
    GtkWidget *editor_discard_bar;
    GPtrArray *snips_categories; /* char * from Snips CHIPS, excluding virtual tabs */

    /* GIF runtime & async HTTP state */
    GtkWidget *gif_online_box;
    GtkWidget *gif_online_masonry;
    GtkWidget *gif_online_cols[8];
    int gif_online_col_h[8];
    int gif_online_ncols;
    GtkWidget *gif_load_more_btn;
    GPtrArray *gif_slots;
    void *soup_session;
    GCancellable *gif_cancellable;
    GCancellable *gif_search_cancellable;
    GCancellable *gif_thumb_cancellable;
    guint gif_online_debounce_id;
    uint64_t gif_search_seq;
    char *gif_online_query;
    char *gif_online_next_cursor;
    bool gif_online_loading_more;
    bool gif_online_search_deferred;
    GHashTable *gif_online_seen_ids;
    char *saved_clip_text;
    GdkTexture *saved_clip_tex;
    bool gif_clip_active;
    bool gif_close_after_restore;
    bool gif_snap_in_flight;
    uint64_t gif_snap_seq;
    char *gif_pending_path;
    bool gif_pending_is_text;
    char *gif_pending_msg;
    bool gif_pending_close;
    uint64_t gif_pending_target_token;
    uint64_t gif_pending_show_gen;
    GHashTable *gif_dl_targets;
    char *last_auto_gif_url;
    gint64 last_auto_gif_us;
    guint gif_sync_retry_id;
    int gif_sync_retry_count;
    GHashTable *clip_html_fallbacks;
    uint64_t clip_html_seq;
    uint64_t gif_dl_seq;
    uint64_t show_generation;

    GtkWidget *footer_label;
    GtkWidget *settings_btn;

    /* Settings view (4 top tabs: General, GIFs & Clips, System, Shortcuts — lazy-built) */
    GtkWidget *stack;
    GtkWidget *settings_box;
    GtkWidget *settings_stack;
    GtkWidget *settings_tab_btns[4];
    GtkWidget *place_desc_label;
    char settings_tab[16];
    bool hotkey_checked;
    bool autostart_checked;
    GtkWidget *theme_btns[3];
    GtkWidget *density_btns[3];
    GtkWidget *accent_btns[5];
    GtkWidget *place_btns[3];
    GtkWidget *limit_btns[4];
    GtkWidget *sw_expand;
    GtkWidget *sw_close_on_pick;
    GtkWidget *sw_close_on_enter;
    GtkWidget *sw_always_on_top;
    GtkWidget *sw_hotkey;
    GtkWidget *sw_snips_hotkey;
    GtkWidget *sw_private_copy_hotkey;
    GtkWidget *clip_limit_btns[5];
    GtkWidget *clip_budget_btns[5];
    GtkWidget *clip_arch_days_btns[6];
    GtkWidget *clip_arch_del_btns[5];
    GtkWidget *snips_tab_btns[4];
    GtkWidget *sw_bg;
    GtkWidget *sw_autostart;
    GtkWidget *sw_clipboard;
    GtkWidget *sw_clip_clear_startup;
    GtkWidget *sw_clip_auto_gif_url;
    GtkWidget *sw_strip_markdown_paste;
    GtkWidget *gif_paste_btns[2];
    GtkWidget *gif_anim_btns[2];
    GtkWidget *sw_gif_restore_clip;
    GtkWidget *gif_prov_btns[2];
    GtkWidget *gif_api_sub_label;
    GtkWidget *gif_api_entry;
    GtkWidget *gif_api_save_btn;
    GtkWidget *gif_api_input_row;
    GtkWidget *gif_api_saved_row;
    GtkWidget *gif_api_saved_label;
    GtkWidget *gif_api_use_btn;
    GtkWidget *gif_legacy_row;
    GtkWidget *gif_legacy_confirm_btn;
    GtkWidget *reinstall_btn;
    GtkWidget *install_bridge_btn;
    GtkWidget *clear_recents_btn;
    GtkWidget *reset_window_btn;
    GtkWidget *recovery_row;
    GtkWidget *rec_gif_btn;
    GtkWidget *rec_clip_btn;
    GtkWidget *recovery_reset_btn;
    bool gif_api_editing;
    bool syncing_settings;
    bool config_read_only;
    bool gif_index_damaged;
    bool clip_index_damaged;
    bool legacy_gif_key_pending;
    bool gnome_login_tip_ok;
    char *config_recovery_msg;
    char *config_status_msg;
    char *clip_dir;
    char *gif_dir;
    char *gif_cache_dir;

    /* Runtime state */
    bool running;
    GQueue cmd_queue;
    guint search_debounce_id;
    char page[32];
    char active_cat[128];
    char query[256];
    char theme[16];
    char density[16];
    char accent[16];
    char placement_mode[16];
    char placement_desc[96];
    bool is_dark;
    bool recents_expanded;
    bool close_on_pick;
    bool close_on_enter;
    bool pending_enter_pick;
    bool pending_enter_shift;
    bool pending_enter_alt;
    bool suppress_search_changed;
    bool always_on_top;
    bool keep_in_background;
    bool start_on_login;
    bool start_hidden;
    bool gnome_session;
    bool snips_hotkey_enabled;
    bool private_copy_hotkey_enabled;
    uint64_t clipboard_limit; /* 50, 0 = unlimited */
    uint64_t clipboard_max_bytes; /* 262144000 */
    uint64_t clipboard_archive_days; /* 7, 0 = never */
    uint64_t clipboard_archive_delete_days; /* 30, 0 = never */
    char snips_default_tab[16]; /* last, inbox, all, clipboard */
    char snips_last_cat[128];
    bool clip_paused;
    gint64 clip_pause_until_us; /* monotonic, 0 = indefinite while paused */
    GCancellable *clip_read_cancel;
    GCancellable *store_cancel;
    guint quit_ibus_id;
    gint64 private_burst_until_us;
    gint64 skip_next_clip_until_us; /* monotonic, one write before deadline, 0 = inactive */
    guint clip_pause_tick_id;
    GtkWidget *clip_pause_btn;
    bool clipboard_enabled;
    bool clipboard_clear_on_startup;
    bool clipboard_auto_gif_url;
    bool strip_markdown_paste;
    bool clipboard_notice_seen;
    bool gnome_login_tip_seen;
    char gif_paste_mode[16];
    char gif_animate_mode[16];
    bool gif_restore_clipboard;
    char gif_provider[16];
    char gif_draft_provider[16];
    bool klipy_key_saved;
    bool giphy_key_saved;
    char gif_content_filter[16];
    bool suppress_next_clip;
    uint64_t clip_seq;
    bool esc_cleared_search;
    bool in_settings;
    bool in_shortcuts;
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
    int gif_cols;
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
} AppCtx;

/* Core host commands & helpers (emocon_host.c) */
void emocon_queue_cmd(AppCtx *ctx, const char *cmd);
#if defined(__GNUC__) || defined(__clang__)
void emocon_queue_cmdf(AppCtx *ctx, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#else
void emocon_queue_cmdf(AppCtx *ctx, const char *fmt, ...);
#endif
char *emocon_escape_tsv(const char *s);
char *emocon_unescape_tsv(const char *s);
void emocon_utf8_truncate(char *buf, size_t max_bytes);
void emocon_set_setting(AppCtx *ctx, const char *k, const char *v);
void emocon_request_view(AppCtx *ctx, bool preserve_scroll);
void emocon_clear_thumb_cache(AppCtx *ctx);
void emocon_request_recents(AppCtx *ctx);
void emocon_request_chips(AppCtx *ctx, const char *page);
void emocon_clear_box(GtkWidget *box);
void emocon_apply_theme(AppCtx *ctx);
void emocon_parse_config_kv(AppCtx *ctx, const char *kv_in);
void emocon_sync_cols_for_width(AppCtx *ctx, int w);
void emocon_deliver_text(AppCtx *ctx, const char *chars, bool should_close);
void emocon_update_pause_ui(AppCtx *ctx);
void emocon_toggle_clip_pause(AppCtx *ctx);
void emocon_request_snip_expand_and_deliver(AppCtx *ctx, const char *title, bool needs_clip, const char *vars_tsv, bool should_close, bool strip_md);
GCancellable *emocon_begin_file_dialog(AppCtx *ctx);
void emocon_cancel_file_dialog(AppCtx *ctx);
AppCtx *emocon_finish_file_dialog(GCancellable *cancel);
void emocon_cancel_snip_request(AppCtx *ctx);
void emocon_request_card_body(AppCtx *ctx, const char *kind, const char *id, bool preview, bool clean);
void emocon_pick_snip(AppCtx *ctx, const char *title, const char *body, bool should_close, bool strip_md);
bool emocon_skip_clipboard_change(AppCtx *ctx, bool local, bool has_formats, gint64 now);
void emocon_cancel_clip_reads(AppCtx *ctx);
bool emocon_is_snip_category(const char *name);
const char *emocon_new_snip_category(AppCtx *ctx);
void emocon_reveal_active_pill(GtkWidget *pill);
void emocon_remember_snips_tab(AppCtx *ctx, const char *cat);
void emocon_deliver_text_for_target(AppCtx *ctx, const char *chars, bool should_close, bool has_preset_token, uint64_t preset_token);
void emocon_save_clipboard_texture(AppCtx *ctx, GdkTexture *tex);
uint64_t emocon_stash_clip_fallback(AppCtx *ctx, GdkTexture *tex);
void emocon_arm_clip_suppress(AppCtx *ctx);
bool emocon_finish_clipboard_paste_delivery(AppCtx *ctx, bool had_focus, bool should_close, const char *pasted_msg, const char *copied_msg);
bool emocon_finish_clipboard_paste_delivery_for_target(AppCtx *ctx, bool had_focus, bool should_close, bool has_preset_token, uint64_t target_token, const char *pasted_msg, const char *copied_msg);
void emocon_flush_pending_edit(AppCtx *ctx);
void emocon_open_in_editor(AppCtx *ctx, const char *path, bool is_clip, const char *watch_key);
void emocon_activate_window_for_typing(AppCtx *ctx, guint32 ev_time);
void emocon_on_entry_click_focus(GtkGestureClick *g, int n_press, double x, double y, gpointer data);
void emocon_update_tab_indicators(AppCtx *ctx);
void emocon_update_cat_indicators(AppCtx *ctx);
void emocon_select_nav_cell(AppCtx *ctx, int idx, bool scroll_into_view);
void emocon_attach_cell_data(AppCtx *ctx, GtkWidget *w, const char *kind, const char *val_id, const char *chars, const char *hover);
void emocon_clear_nav_cells(AppCtx *ctx);
void emocon_rebuild_nav_cells(AppCtx *ctx, int preferred_idx);
void emocon_on_tone_clicked(GtkButton *btn, gpointer data);
void emocon_quit(AppCtx *ctx);
bool emocon_skip_delivery_for_test(AppCtx *ctx, bool should_close);
void emocon_hide_or_quit(AppCtx *ctx);
unsigned long emocon_get_window_xid(AppCtx *ctx);
uint64_t emocon_host_next_cmd_len(uint64_t handle);

/* Multi-monitor placement & geometry persistence (emocon_placement.c) */
void emocon_save_window_geometry(AppCtx *ctx);
void emocon_prepare_show_pos(AppCtx *ctx);
gboolean emocon_on_window_tick(gpointer data);
void emocon_on_window_realize(GtkWidget *w, gpointer data);
void emocon_on_window_map(GtkWidget *w, gpointer data);
gboolean emocon_on_window_close_request(GtkWindow *w, gpointer data);

/* Drawing & custom widgets (emocon_draw.c) */
void emocon_draw_title_gear(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_chip_plus(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_title_close(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_back_arrow(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_chevron(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_cat_icon(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_resize_grip(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_icon_pin(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_icon_edit(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_icon_view(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_card_eye(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_card_archive(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_card_note(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_card_restore(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_icon_save(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_icon_trash(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_icon_undo(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_icon_redo(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
void emocon_draw_icon_grip(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data);
GtkWidget *emocon_make_vector_btn(const char *css_class, int btn_sz, int icon_sz, GtkDrawingAreaDrawFunc fn, gpointer fn_data);
GtkWidget *emocon_make_tone_strip(AppCtx *ctx, GtkWidget **out_areas);
void emocon_redraw_tone_swatches(AppCtx *ctx);
GtkWidget *emocon_wrap_with_thin_scrollbar(AppCtx *ctx, GtkWidget *sw);

/* Right-click Action Sheet (emocon_sheet.c) */
void emocon_open_snip_editor(AppCtx *ctx, const char *orig_title, const char *title, const char *cat, const char *tags, const char *body);
void emocon_close_snip_editor(AppCtx *ctx, bool force);
bool emocon_editor_handle_key(AppCtx *ctx, guint keyval, GdkModifierType state);
void emocon_on_editor_saved(AppCtx *ctx, const char *final_title, const char *cat);
void emocon_on_editor_error(AppCtx *ctx, const char *msg);
void emocon_open_quicklook_sheet(AppCtx *ctx, const char *kind, const char *val_id, const char *title, const char *body_or_path, bool is_image);
void emocon_open_template_sheet(AppCtx *ctx, const char *title, bool needs_clip, char **var_names, int n_vars, bool should_close, bool strip_md);
/* NULL creates a category, otherwise rename or delete the existing category. */
void emocon_open_cat_manage_sheet(AppCtx *ctx, const char *existing_cat);
void emocon_refresh_editor_cat_pills(AppCtx *ctx);
void emocon_dismiss_action_sheet(AppCtx *ctx);
void emocon_request_item_sheet(AppCtx *ctx, const char *kind, const char *val_id, const char *chars, const char *hover);
void emocon_populate_item_sheet(AppCtx *ctx, char *info_buf);
void emocon_on_sheet_pin_result(AppCtx *ctx, bool pinned);
void emocon_open_add_snippet_sheet(AppCtx *ctx);
void emocon_open_add_text_snippet_sheet(AppCtx *ctx);
void emocon_open_add_gif_sheet(AppCtx *ctx);
void emocon_open_online_gif_sheet(AppCtx *ctx, const char *title, const char *gif_url, const char *tags);

/* Animated GIF playback, masonry, bounded streaming & auto-restore paste (emocon_gif.c) */
typedef void (*EmoconBoundedCopyDone)(bool ok, bool oversize, gsize written, gpointer user_data);
void emocon_stream_copy_bounded_async(
    GInputStream *in_stream,
    const char *dst_path,
    gsize max_bytes,
    GCancellable *cancellable,
    EmoconBoundedCopyDone cb,
    gpointer user_data);
void emocon_gif_init(AppCtx *ctx);
GtkWidget *emocon_gif_create_picture(AppCtx *ctx, GtkWidget *card, const char *gif_path, int target_h, int img_w, int img_h);
void emocon_gif_clear_slots(AppCtx *ctx);
void emocon_gif_sync_playback(AppCtx *ctx);
void emocon_gif_pause_all(AppCtx *ctx, bool unload_animations);
void emocon_gif_cancel_pending_restore(AppCtx *ctx);
void emocon_gif_invalidate_snapshot(AppCtx *ctx);
void emocon_gif_discard_pending_restore(AppCtx *ctx);
void emocon_gif_attach_drag_source(GtkWidget *w, const char *gif_path);
void emocon_gif_attach_drop_target(AppCtx *ctx, GtkWidget *target);
void emocon_deliver_gif_file(AppCtx *ctx, const char *path, bool should_close, bool restore_clipboard);
void emocon_deliver_gif_file_for_target(AppCtx *ctx, const char *path, bool should_close, bool restore_clipboard, bool has_preset_token, uint64_t preset_token);
void emocon_deliver_clipboard_text(AppCtx *ctx, const char *text, bool should_close, bool restore_clipboard, const char *pasted_msg);
bool emocon_text_needs_clipboard_paste(const char *text, size_t len);
uint64_t emocon_gif_stash_dl_target(AppCtx *ctx, uint64_t target_token, uint64_t show_gen);
bool emocon_gif_take_dl_target(AppCtx *ctx, uint64_t req_id, uint64_t *out_token, uint64_t *out_gen);
void emocon_gif_copy_file_to_clipboard(AppCtx *ctx, const char *gif_path);
void emocon_gif_download_url(AppCtx *ctx, const char *url, const char *title, const char *cat, const char *tags);
void emocon_gif_download_and_pin_url(AppCtx *ctx, const char *url, const char *title, const char *cat, const char *tags);
void emocon_gif_download_and_deliver_url(AppCtx *ctx, const char *url, const char *title, const char *cat, const char *tags, bool should_close);
void emocon_gif_download_url_with_fallback(AppCtx *ctx, const char *url, const char *title, const char *cat, const char *tags, GdkTexture *fallback_tex);
void emocon_gif_schedule_online_query(AppCtx *ctx, const char *query);
void emocon_gif_reset_online_view(AppCtx *ctx);
void emocon_gif_http_search(AppCtx *ctx, const char *provider, uint64_t seq, bool append, const char *url, const char *query, const char *cursor, uint64_t cache_gen);
void emocon_gif_apply_online_results(AppCtx *ctx, char *buf);
void emocon_gif_open_file_chooser(AppCtx *ctx);
void emocon_gif_cleanup(AppCtx *ctx);

/* Settings view (4 top tabs, lazy-built) (emocon_settings.c) */
void emocon_sync_settings_ui(AppCtx *ctx);
void emocon_settings_sync_ui(AppCtx *ctx);
void emocon_settings_sync_private_copy_hotkey(AppCtx *ctx, bool bound);
void emocon_apply_hotkey_state(AppCtx *ctx, bool main_bound, bool snips_bound, const char *status_msg);
void emocon_apply_autostart_state(AppCtx *ctx, bool enabled, int keep_bg_opt, const char *status_msg);
void emocon_show_settings(AppCtx *ctx);
void emocon_show_settings_tab(AppCtx *ctx, const char *tab);
void emocon_step_settings_tab(AppCtx *ctx, int dir);
void emocon_show_shortcuts(AppCtx *ctx);
void emocon_discard_pending_gif_api_draft(AppCtx *ctx);
void emocon_close_overlays(AppCtx *ctx);
void emocon_on_settings_toggle(GtkButton *btn, gpointer data);
void emocon_on_reset_window(GtkButton *btn, gpointer data);

#endif
