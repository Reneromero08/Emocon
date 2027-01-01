/* Production-C regression suite for tracked GIF responses, strict parsing,
 * bounded request-map eviction, and lossless length-aware command transport. */
#include "emocon_internal.h"

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Minimal Blood FFI stubs so production C units link standalone without the Blood runtime. */
uint64_t emocon_blood_grid_cols(uint64_t w) { (void)w; return (8ULL << 16) | (3ULL << 8) | 8ULL; }
uint64_t emocon_blood_grid_cols_density(uint64_t w, uint64_t d) { (void)w; (void)d; return (8ULL << 16) | (3ULL << 8) | 8ULL; }
int64_t emocon_blood_place_x(uint64_t m, int64_t sx, int64_t sy, int64_t px, int64_t py, int64_t mx, int64_t my, int64_t mw, int64_t mh, int64_t ww, int64_t wh, int64_t mg) {
    (void)m;(void)sx;(void)sy;(void)px;(void)py;(void)mx;(void)my;(void)mw;(void)mh;(void)ww;(void)wh;(void)mg;
    return 0;
}
int64_t emocon_blood_place_y(uint64_t m, int64_t sx, int64_t sy, int64_t px, int64_t py, int64_t mx, int64_t my, int64_t mw, int64_t mh, int64_t ww, int64_t wh, int64_t mg) {
    (void)m;(void)sx;(void)sy;(void)px;(void)py;(void)mx;(void)my;(void)mw;(void)mh;(void)ww;(void)wh;(void)mg;
    return 0;
}
void emocon_blood_write_next_pos(int64_t x, int64_t y) { (void)x; (void)y; }
uint64_t emocon_blood_gif_cols(uint64_t w) { (void)w; return 2; }
uint64_t emocon_blood_gif_tile_h(uint64_t cw, uint64_t iw, uint64_t ih) { (void)cw;(void)iw;(void)ih; return 120; }
uint64_t emocon_blood_valid_gif_header(uint64_t lo, uint64_t hi) { (void)lo;(void)hi; return 1; }
uint64_t emocon_blood_should_close_pick(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { (void)a;(void)b;(void)c;(void)d; return 0; }

extern void emocon_host_apply_response(
    uint64_t handle, const uint8_t *kind_b, size_t kind_len,
    const uint8_t *payload_b, size_t payload_len);
extern uint64_t emocon_host_take_cmd(uint64_t handle, uint8_t *out, size_t cap);
extern uint64_t emocon_host_verify_png(const uint8_t *data, size_t len);

static bool g_win_visible = true;
static int g_file_deliveries = 0;
static int g_url_commits = 0;
static char g_last_path[512] = {0};
static char g_last_url[512] = {0};
static bool g_last_close = false;
static bool g_last_restore = false;
static bool g_last_has_tok = false;
static uint64_t g_last_tok = 0;

gboolean __wrap_gtk_widget_get_visible(GtkWidget *w) { (void)w; return g_win_visible ? TRUE : FALSE; }
gboolean __wrap_gtk_window_is_active(GtkWindow *w) { (void)w; return FALSE; }
GdkDisplay *__wrap_gdk_display_get_default(void) { return NULL; }

void __wrap_emocon_deliver_gif_file_for_target(
    AppCtx *ctx, const char *path, bool should_close, bool restore_clipboard,
    bool has_preset_token, uint64_t preset_token)
{
    (void)ctx;
    g_file_deliveries++;
    snprintf(g_last_path, sizeof(g_last_path), "%s", path ? path : "");
    g_last_close = should_close;
    g_last_restore = restore_clipboard;
    g_last_has_tok = has_preset_token;
    g_last_tok = preset_token;
}

int __wrap_emocon_ibus_commit_for_target(const char *utf8_text, uint64_t target_token) {
    g_url_commits++;
    snprintf(g_last_url, sizeof(g_last_url), "%s", utf8_text ? utf8_text : "");
    g_last_tok = target_token;
    return 1;
}

static void send_resp(AppCtx *ctx, const char *kind, const char *payload) {
    emocon_host_apply_response(
        (uint64_t)(uintptr_t)ctx,
        (const uint8_t *)kind, strlen(kind),
        (const uint8_t *)payload, strlen(payload));
}

int main(void) {
    unsetenv("EMOCON_SELFTEST");
    unsetenv("EMOCON_NO_DELIVER");
    AppCtx *ctx = g_new0(AppCtx, 1);
    ctx->running = true;
    ctx->win = (GtkWidget *)(uintptr_t)0x1;
    ctx->show_generation = 10;
    g_queue_init(&ctx->cmd_queue);

    /* 1. Valid tracked file containing embedded literal tabs -> original target gets intact path */
    uint64_t r1 = emocon_gif_stash_dl_target(ctx, 0xAAAA, 10);
    char p1[256];
    snprintf(p1, sizeof(p1), "%" PRIu64 "\t1\t0\t/tmp/dir\twith\ttabs/party.gif", r1);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", p1);
    assert(g_file_deliveries == 1);
    assert(strcmp(g_last_path, "/tmp/dir\twith\ttabs/party.gif") == 0);
    assert(g_last_close == true && g_last_restore == false && g_last_has_tok && g_last_tok == 0xAAAA);

    /* 2. Valid tracked URL (exercises production emocon_deliver_text_for_target) */
    uint64_t r2 = emocon_gif_stash_dl_target(ctx, 0xBBBB, 10);
    char p2[256];
    snprintf(p2, sizeof(p2), "%" PRIu64 "\t0\thttps://media.giphy.com/a\tb/cat.gif", r2);
    send_resp(ctx, "GIF_DELIVER_URL_TRACKED", p2);
    assert(g_url_commits == 1);
    assert(strcmp(g_last_url, "https://media.giphy.com/a\tb/cat.gif") == 0);
    assert(g_last_tok == 0xBBBB);

    /* 3. Zero, negative, overflowing, leading-zero, or missing ID -> NO delivery */
    uint64_t r3 = emocon_gif_stash_dl_target(ctx, 0xCCCC, 10);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", "0\t1\t1\t/tmp/a.gif");
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", "-1\t1\t1\t/tmp/a.gif");
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", "18446744073709551616\t1\t1\t/tmp/a.gif");
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", "99999999999999999999999\t1\t1\t/tmp/a.gif");
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", "\t1\t1\t/tmp/a.gif");
    char lead0[128];
    snprintf(lead0, sizeof(lead0), "0%" PRIu64 "\t1\t1\t/tmp/a.gif", r3);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", lead0);
    assert(g_file_deliveries == 1);

    /* 4. Malformed close/restore/path -> NO delivery AND live req_id NOT consumed! */
    char bad_b1[128], bad_b2[128], bad_b3[128];
    snprintf(bad_b1, sizeof(bad_b1), "%" PRIu64 "\t10\t1\t/tmp/a.gif", r3);
    snprintf(bad_b2, sizeof(bad_b2), "%" PRIu64 "\t1\tyes\t/tmp/a.gif", r3);
    snprintf(bad_b3, sizeof(bad_b3), "%" PRIu64 "\t1\t1\t", r3);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", bad_b1);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", bad_b2);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", bad_b3);
    assert(g_file_deliveries == 1);
    char ok3[128];
    snprintf(ok3, sizeof(ok3), "%" PRIu64 "\t1\t1\t/tmp/survived.gif", r3);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", ok3);
    assert(g_file_deliveries == 2 && g_last_tok == 0xCCCC);

    /* 5 & 6. Competing outstanding requests + replay protection */
    uint64_t ra = emocon_gif_stash_dl_target(ctx, 0x1111, 10);
    uint64_t rb = emocon_gif_stash_dl_target(ctx, 0x2222, 10);
    char pb[128], pa[128];
    snprintf(pb, sizeof(pb), "%" PRIu64 "\t0\t1\t/tmp/b.gif", rb);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", pb);
    assert(g_file_deliveries == 3 && g_last_tok == 0x2222);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", pb);
    assert(g_file_deliveries == 3);
    snprintf(pa, sizeof(pa), "%" PRIu64 "\t0\t1\t/tmp/a.gif", ra);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", pa);
    assert(g_file_deliveries == 4 && g_last_tok == 0x1111);

    /* 7. Hidden picker or obsolete generation -> NO delivery */
    uint64_t rh = emocon_gif_stash_dl_target(ctx, 0x3333, 10);
    g_win_visible = false;
    char ph[128];
    snprintf(ph, sizeof(ph), "%" PRIu64 "\t1\t1\t/tmp/hidden.gif", rh);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", ph);
    assert(g_file_deliveries == 4);
    g_win_visible = true;
    uint64_t rold = emocon_gif_stash_dl_target(ctx, 0x4444, 9);
    char pold[128];
    snprintf(pold, sizeof(pold), "%" PRIu64 "\t1\t1\t/tmp/old.gif", rold);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", pold);
    assert(g_file_deliveries == 4);

    /* 8. Missing target / EMOCON_TARGET_INVALID -> manual fallback only (0 direct URL commits) */
    uint64_t rinv_u = emocon_gif_stash_dl_target(ctx, EMOCON_TARGET_INVALID, 10);
    char pinv_u[128];
    snprintf(pinv_u, sizeof(pinv_u), "%" PRIu64 "\t0\thttps://media.giphy.com/no-inject.gif", rinv_u);
    send_resp(ctx, "GIF_DELIVER_URL_TRACKED", pinv_u);
    assert(g_url_commits == 1);
    uint64_t rinv = emocon_gif_stash_dl_target(ctx, EMOCON_TARGET_INVALID, 10);
    char pinv[128];
    snprintf(pinv, sizeof(pinv), "%" PRIu64 "\t0\t1\t/tmp/inv.gif", rinv);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", pinv);
    assert(g_file_deliveries == 5 && g_last_has_tok && g_last_tok == EMOCON_TARGET_INVALID);

    /* 9. Production bounded request-map eviction (>64 entries) -> oldest evicted, no retargeting */
    uint64_t r_first = emocon_gif_stash_dl_target(ctx, 0x5555, 10);
    for (int i = 0; i < 70; i++) emocon_gif_stash_dl_target(ctx, (uint64_t)(0x6000 + i), 10);
    assert(g_hash_table_size(ctx->gif_dl_targets) <= 64);
    char pfirst[128];
    snprintf(pfirst, sizeof(pfirst), "%" PRIu64 "\t1\t1\t/tmp/evicted.gif", r_first);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", pfirst);
    assert(g_file_deliveries == 5);

    /* 10. Oversized transport command rejected (NEVER truncated) + req_id released;
     * 65,535 / 65,536 / 65,537 / 80,000-byte ADDSNIP transfers 100% lossless via next_cmd_len! */
    uint64_t rov = emocon_gif_stash_dl_target(ctx, 0x7777, 10);
    GString *huge_gif = g_string_new("");
    g_string_append_printf(huge_gif, "GIF_IMPORT_AND_PICK\t%" PRIu64 "\t1\t1\t/tmp/x.gif\t", rov);
    for (int i = 0; i < 70000; i++) g_string_append_c(huge_gif, 'X');
    emocon_queue_cmd(ctx, huge_gif->str);
    g_string_free(huge_gif, TRUE);
    uint8_t small_buf[65536];
    assert(emocon_host_take_cmd((uint64_t)(uintptr_t)ctx, small_buf, sizeof(small_buf)) == 0);
    assert(!emocon_gif_take_dl_target(ctx, rov, NULL, NULL));

    size_t test_lens[4] = { 65535, 65536, 65537, 80000 };
    for (int ti = 0; ti < 4; ti++) {
        GString *sn = g_string_new("ADDSNIP\tBig\tWork\t\t");
        while (sn->len + 4 < test_lens[ti]) g_string_append_c(sn, 'A');
        g_string_append(sn, "\xF0\x9F\x94\xA5");
        emocon_queue_cmd(ctx, sn->str);
        uint64_t need = emocon_host_next_cmd_len((uint64_t)(uintptr_t)ctx);
        assert(need == sn->len);
        uint8_t *dyn = (uint8_t *)g_malloc(need);
        uint64_t got = emocon_host_take_cmd((uint64_t)(uintptr_t)ctx, dyn, need);
        assert(got == sn->len && memcmp(dyn, sn->str, sn->len) == 0);
        g_free(dyn);
        g_string_free(sn, TRUE);
    }

    /* 11. Consecutive queue test: >1 MiB oversize -> valid 80 KB command -> 11-byte RECENT!
     * Rejecting the oversized entry MUST consume ONLY that entry so BOTH valid commands arrive intact! */
    GString *over1m = g_string_new("ADDSNIP\tTooBig\tWork\t\t");
    g_string_set_size(over1m, EMOCON_MAX_CMD_BYTES + 100);
    memset(over1m->str + 21, 'B', EMOCON_MAX_CMD_BYTES + 79);
    over1m->str[EMOCON_MAX_CMD_BYTES + 99] = '\0';
    emocon_queue_cmd(ctx, over1m->str);
    GString *valid80k = g_string_new("ADDSNIP\tSurvives\tWork\t\t");
    while (valid80k->len < 80000) g_string_append_c(valid80k, 'Z');
    emocon_queue_cmd(ctx, valid80k->str);
    emocon_queue_cmd(ctx, "RECENT\te\t\xF0\x9F\x98\x80");
    /* Pop 1: oversized command rejected via small buffer (just like Blood's outer loop) -> returns 0 */
    assert(emocon_host_next_cmd_len((uint64_t)(uintptr_t)ctx) > EMOCON_MAX_CMD_BYTES);
    assert(emocon_host_take_cmd((uint64_t)(uintptr_t)ctx, small_buf, sizeof(small_buf)) == 0);
    /* Pop 2: 80 KB command STILL at queue head and received 100% intact! */
    uint64_t need80 = emocon_host_next_cmd_len((uint64_t)(uintptr_t)ctx);
    assert(need80 == valid80k->len);
    uint8_t *buf80 = (uint8_t *)g_malloc(need80);
    assert(emocon_host_take_cmd((uint64_t)(uintptr_t)ctx, buf80, need80) == need80);
    assert(memcmp(buf80, valid80k->str, need80) == 0);
    g_free(buf80);
    /* Pop 3: 11-byte RECENT STILL queued and received intact! */
    uint64_t need_r = emocon_host_next_cmd_len((uint64_t)(uintptr_t)ctx);
    assert(need_r == strlen("RECENT\te\t\xF0\x9F\x98\x80"));
    assert(emocon_host_take_cmd((uint64_t)(uintptr_t)ctx, small_buf, sizeof(small_buf)) == need_r);
    assert(emocon_host_next_cmd_len((uint64_t)(uintptr_t)ctx) == 0);
    g_string_free(over1m, TRUE);
    g_string_free(valid80k, TRUE);

    /* 12. Reversible TSV round-trip with tabs, CR, LF, and backslashes in paths */
    const char *weird_path = "/tmp/dir\twith\r\nweird\\chars/file.json";
    char *esc = emocon_escape_tsv(weird_path);
    assert(strchr(esc, '\t') == NULL && strchr(esc, '\r') == NULL && strchr(esc, '\n') == NULL);
    char *unesc = emocon_unescape_tsv(esc);
    assert(strcmp(unesc, weird_path) == 0);
    g_free(esc);
    g_free(unesc);

    /* 13. Authoritative storage dir + index-damaged KV parsing (P1-2 / P1-4) and preservation across updates */
    emocon_parse_config_kv(ctx,
        "clip_dir=C:\\\\Users\\\\Me\\\\.cache\\\\emocon\\\\clip\n"
        "gif_dir=/tmp/my\\tgifs\n"
        "gif_cache_dir=/tmp/my\\ncache\n"
        "clip_index_damaged=1\n"
        "gif_index_damaged=1\n");
    assert(ctx->clip_dir && strcmp(ctx->clip_dir, "C:\\Users\\Me\\.cache\\emocon\\clip") == 0);
    assert(ctx->gif_dir && strcmp(ctx->gif_dir, "/tmp/my\tgifs") == 0);
    assert(ctx->gif_cache_dir && strcmp(ctx->gif_cache_dir, "/tmp/my\ncache") == 0);
    assert(ctx->clip_index_damaged == true && ctx->gif_index_damaged == true);
    /* Subsequent CONFIG update omitting dirs preserves authoritative dirs while clearing damaged flags */
    emocon_parse_config_kv(ctx, "theme=dark\nclip_index_damaged=0\ngif_index_damaged=0\n");
    assert(ctx->clip_dir && strcmp(ctx->clip_dir, "C:\\Users\\Me\\.cache\\emocon\\clip") == 0);
    assert(ctx->gif_dir && strcmp(ctx->gif_dir, "/tmp/my\tgifs") == 0);
    assert(ctx->gif_cache_dir && strcmp(ctx->gif_cache_dir, "/tmp/my\ncache") == 0);
    assert(ctx->clip_index_damaged == false && ctx->gif_index_damaged == false);

    /* Virtual tabs are display choices. The editor sends General for Inbox. */
    assert(!emocon_is_snip_category("iNbOx") && emocon_is_snip_category("General"));
    assert(!strcmp(ctx->snips_default_tab, "last") && !strcmp(ctx->snips_last_cat, "Inbox"));
    emocon_parse_config_kv(ctx, "snips_default_tab=inbox\nsnips_last_cat=gEnErAl\n");
    assert(!strcmp(ctx->snips_default_tab, "inbox") && !strcmp(ctx->snips_last_cat, "Inbox"));
    emocon_parse_config_kv(ctx, "snips_default_tab=clipboard\nsnips_last_cat=All\n");
    assert(!strcmp(ctx->snips_default_tab, "clipboard") && !strcmp(ctx->snips_last_cat, "All"));
    emocon_parse_config_kv(ctx, "snips_default_tab=all\nsnips_last_cat=TRASH\n");
    assert(!strcmp(ctx->snips_default_tab, "all") && !strcmp(ctx->snips_last_cat, "Inbox"));
    g_strlcpy(ctx->page, "snippets", sizeof(ctx->page));
    g_strlcpy(ctx->active_cat, "Inbox", sizeof(ctx->active_cat));
    assert(!strcmp(emocon_new_snip_category(ctx), "General"));
    g_strlcpy(ctx->active_cat, "Code", sizeof(ctx->active_cat));
    assert(!strcmp(emocon_new_snip_category(ctx), "Code"));
    ctx->page[0] = ctx->active_cat[0] = '\0';

    /* 14. GIF_PROVIDER_STATE preserves pending-legacy-key flag from optional 5th tab field (P1-C) */
    send_resp(ctx, "GIF_PROVIDER_STATE", "klipy\t0\t1\tSelected KLIPY\t1");
    assert(strcmp(ctx->gif_provider, "klipy") == 0);
    assert(ctx->klipy_key_saved == false && ctx->giphy_key_saved == true && ctx->legacy_gif_key_pending == true);
    send_resp(ctx, "GIF_PROVIDER_STATE", "giphy\t0\t1\tConfirmed GIPHY\t0");
    assert(strcmp(ctx->gif_provider, "giphy") == 0 && ctx->legacy_gif_key_pending == false);

    /* 15. Independent INDEX_HEALTH response flips C damage flags right alongside GIF_IMPORT_FAIL /
     *     CLIP_FALLBACK_IMG and clears them immediately on automatic mid-session reload (P2-B)! */
    uint64_t rf_h = emocon_gif_stash_dl_target(ctx, 0x7777, 10);
    char fail_h[64];
    snprintf(fail_h, sizeof(fail_h), "%" PRIu64 "\tGIF index damaged", rf_h);
    send_resp(ctx, "GIF_IMPORT_FAIL", fail_h);
    assert(!emocon_gif_take_dl_target(ctx, rf_h, NULL, NULL));
    send_resp(ctx, "INDEX_HEALTH", "1\t0");
    assert(ctx->gif_index_damaged == true && ctx->clip_index_damaged == false);
    send_resp(ctx, "INDEX_HEALTH", "1\t1");
    assert(ctx->gif_index_damaged == true && ctx->clip_index_damaged == true);
    send_resp(ctx, "INDEX_HEALTH", "0\t0");
    assert(ctx->gif_index_damaged == false && ctx->clip_index_damaged == false);

    /* 16. Genuine bounded libpng decoder verification (emocon_host_verify_png — P2-C):
     *     accepts valid 8x8 Huffman-compressed PNG and rejects corrupt-Adler-32 Huffman PNG
     *     even when EVERY chunk CRC-32 is valid! */
    static const uint8_t good_huff_png[74] = {
        137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82,
        0, 0, 0, 8, 0, 0, 0, 8, 8, 2, 0, 0, 0, 75, 109, 41,
        220, 0, 0, 0, 17, 73, 68, 65, 84, 120, 218, 99, 224, 18, 145, 195,
        138, 24, 134, 150, 4, 0, 216, 19, 15, 1, 189, 125, 76, 170, 0, 0,
        0, 0, 73, 69, 78, 68, 174, 66, 96, 130
    };
    static const uint8_t bad_huff_adler_png[74] = {
        137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82,
        0, 0, 0, 8, 0, 0, 0, 8, 8, 2, 0, 0, 0, 75, 109, 41,
        220, 0, 0, 0, 17, 73, 68, 65, 84, 120, 218, 99, 224, 18, 145, 195,
        138, 24, 134, 150, 4, 0, 216, 19, 15, 0, 202, 122, 124, 60, 0, 0,
        0, 0, 73, 69, 78, 68, 174, 66, 96, 130
    };
    uint64_t dims_ok = emocon_host_verify_png(good_huff_png, sizeof(good_huff_png));
    assert((dims_ok >> 32) == 8ULL && (dims_ok & 0xFFFFFFFFULL) == 8ULL);
    assert(emocon_host_verify_png(bad_huff_adler_png, sizeof(bad_huff_adler_png)) == 0ULL);

    /* 17. Multiline, tabbed, or >2KB text routes to plain-text clipboard paste (bypassing IME commit_string) */
    assert(!emocon_text_needs_clipboard_paste("🔥", strlen("🔥")));
    assert(!emocon_text_needs_clipboard_paste("single line snippet", strlen("single line snippet")));
    assert(emocon_text_needs_clipboard_paste("line 1\nline 2", strlen("line 1\nline 2")));
    assert(emocon_text_needs_clipboard_paste("col1\tcol2", strlen("col1\tcol2")));
    assert(emocon_text_needs_clipboard_paste("cr\rline", strlen("cr\rline")));
    char long_single[2100];
    memset(long_single, 'a', sizeof(long_single) - 1);
    long_single[sizeof(long_single) - 1] = '\0';
    assert(emocon_text_needs_clipboard_paste(long_single, sizeof(long_single) - 1));

    /* One private selection can produce empty offers, local restores and
     * multiple external format notifications before the payload settles. */
    ctx->skip_next_clip_until_us = 6000000;
    ctx->suppress_next_clip = true;
    assert(emocon_skip_clipboard_change(ctx, true, true, 1000000));
    assert(emocon_skip_clipboard_change(ctx, false, false, 1100000));
    assert(ctx->skip_next_clip_until_us == 6000000);
    assert(emocon_skip_clipboard_change(ctx, false, true, 1200000));
    assert(ctx->skip_next_clip_until_us == 0);
    assert(emocon_skip_clipboard_change(ctx, false, true, 1650000));
    assert(!emocon_skip_clipboard_change(ctx, false, true, 1700001));
    ctx->skip_next_clip_until_us = 2000000;
    assert(!emocon_skip_clipboard_change(ctx, false, true, 2000001));
    assert(ctx->skip_next_clip_until_us == 0);

    /* A second action replaces only the pending read. Cancelled clipboard
     * completions must see cancellation even after AppCtx has been released. */
    emocon_queue_cmd(ctx, "RECENTS");
    guint queued = ctx->cmd_queue.length;
    emocon_request_card_body(ctx, "archive_clip", "id", true, false);
    assert(ctx->pending_body_preview && !ctx->sheet_is_quicklook);
    emocon_request_card_body(ctx, "snippet", "A\tB\\C=\n", false, false);
    assert(!ctx->pending_body_preview && !strcmp(ctx->pending_body_kind, "snippet"));
    assert(ctx->cmd_queue.length == queued + 1);
    assert(!strcmp(ctx->snip_read_cmd, "SNIP_GET_BODY\tA\\tB\\\\C=\\n"));
    emocon_pick_snip(ctx, "New", "{{clipboard}}", true, true);
    assert(!ctx->pending_body_kind[0] && ctx->cmd_queue.length == queued + 1);
    assert(!strcmp(ctx->snip_read_cmd, "SNIP_TEMPLATE_CHECK\tNew"));
    GCancellable *held = g_cancellable_new();
    ctx->template_cancel = g_object_ref(held);
    ctx->template_pending_needs_clip = true;
    emocon_dismiss_action_sheet(ctx);
    assert(g_cancellable_is_cancelled(held) && !ctx->template_cancel);
    g_object_unref(held);
    assert(!ctx->template_pending_title && !ctx->template_pending_should_close);
    assert(!ctx->template_pending_strip_md && !ctx->template_pending_needs_clip);
    assert(!ctx->snip_read_cmd && ctx->cmd_queue.length == queued);
    send_resp(ctx, "SNIP_EXPANDED", "late reply");
    assert(ctx->cmd_queue.length == queued);
    emocon_request_snip_expand_and_deliver(ctx, "A\tB", false, "who=x=y\\n", false, true);
    assert(g_str_has_prefix(ctx->snip_read_cmd, "SNIP_EXPAND_CLEAN\tA\\tB\t\t"));
    assert(g_str_has_suffix(ctx->snip_read_cmd, "\twho=x=y\\n"));
    emocon_dismiss_action_sheet(ctx);
    assert(ctx->cmd_queue.length == queued);
    GCancellable *old_dialog = g_object_ref(emocon_begin_file_dialog(ctx));
    GCancellable *dialog = g_object_ref(emocon_begin_file_dialog(ctx));
    assert(g_cancellable_is_cancelled(old_dialog) && !emocon_finish_file_dialog(old_dialog));
    emocon_dismiss_action_sheet(ctx);
    assert(g_cancellable_is_cancelled(dialog) && !emocon_finish_file_dialog(dialog));
    g_object_unref(dialog);
    g_object_unref(old_dialog);
    setenv("EMOCON_NO_DELIVER", "1", 1);
    int commits_before = g_url_commits;
    emocon_deliver_text_for_target(ctx, "isolated", false, true, 1);
    assert(g_url_commits == commits_before);
    unsetenv("EMOCON_NO_DELIVER");
    g_free(ctx->clip_dir);
    g_free(ctx->gif_dir);
    g_free(ctx->gif_cache_dir);
    g_hash_table_destroy(ctx->gif_dl_targets);
    g_queue_clear_full(&ctx->cmd_queue, g_free);
    g_free(ctx);
    printf("ok: production-C protocol, private-copy, cancellation, and template cases passed!\n");
    return 0;
}
