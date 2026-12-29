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

typedef struct { uint64_t token; uint64_t gen; } TestDlTarget;

static uint64_t insert_req(AppCtx *ctx, uint64_t token, uint64_t gen) {
    if (!ctx->gif_dl_targets) {
        ctx->gif_dl_targets = g_hash_table_new_full(g_int64_hash, g_int64_equal, g_free, g_free);
    }
    if (g_hash_table_size(ctx->gif_dl_targets) >= 64) {
        GHashTableIter it;
        gpointer k = NULL, v = NULL;
        uint64_t oldest = UINT64_MAX;
        bool found = false;
        g_hash_table_iter_init(&it, ctx->gif_dl_targets);
        while (g_hash_table_iter_next(&it, &k, &v)) {
            uint64_t id = *(uint64_t *)k;
            if (!found || id < oldest) { oldest = id; found = true; }
        }
        if (found) g_hash_table_remove(ctx->gif_dl_targets, &oldest);
    }
    ctx->gif_dl_seq++;
    uint64_t *kp = g_new(uint64_t, 1);
    *kp = ctx->gif_dl_seq;
    TestDlTarget *vp = g_new(TestDlTarget, 1);
    vp->token = token;
    vp->gen = gen;
    g_hash_table_insert(ctx->gif_dl_targets, kp, vp);
    return ctx->gif_dl_seq;
}

static void send_resp(AppCtx *ctx, const char *kind, const char *payload) {
    emocon_host_apply_response(
        (uint64_t)(uintptr_t)ctx,
        (const uint8_t *)kind, strlen(kind),
        (const uint8_t *)payload, strlen(payload));
}

int main(void) {
    unsetenv("EMOCON_SELFTEST");
    AppCtx *ctx = g_new0(AppCtx, 1);
    ctx->running = true;
    ctx->win = (GtkWidget *)(uintptr_t)0x1;
    ctx->show_generation = 10;
    g_queue_init(&ctx->cmd_queue);

    /* 1. Valid tracked file containing embedded literal tabs -> original target gets intact path */
    uint64_t r1 = insert_req(ctx, 0xAAAA, 10);
    char p1[256];
    snprintf(p1, sizeof(p1), "%" PRIu64 "\t1\t0\t/tmp/dir\twith\ttabs/party.gif", r1);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", p1);
    assert(g_file_deliveries == 1);
    assert(strcmp(g_last_path, "/tmp/dir\twith\ttabs/party.gif") == 0);
    assert(g_last_close == true && g_last_restore == false && g_last_has_tok && g_last_tok == 0xAAAA);

    /* 2. Valid tracked URL (exercises production emocon_deliver_text_for_target) */
    uint64_t r2 = insert_req(ctx, 0xBBBB, 10);
    char p2[256];
    snprintf(p2, sizeof(p2), "%" PRIu64 "\t0\thttps://media.giphy.com/a\tb/cat.gif", r2);
    send_resp(ctx, "GIF_DELIVER_URL_TRACKED", p2);
    assert(g_url_commits == 1);
    assert(strcmp(g_last_url, "https://media.giphy.com/a\tb/cat.gif") == 0);
    assert(g_last_tok == 0xBBBB);

    /* 3. Zero, negative, overflowing, leading-zero, or missing ID -> NO delivery */
    uint64_t r3 = insert_req(ctx, 0xCCCC, 10);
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
    uint64_t ra = insert_req(ctx, 0x1111, 10);
    uint64_t rb = insert_req(ctx, 0x2222, 10);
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
    uint64_t rh = insert_req(ctx, 0x3333, 10);
    g_win_visible = false;
    char ph[128];
    snprintf(ph, sizeof(ph), "%" PRIu64 "\t1\t1\t/tmp/hidden.gif", rh);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", ph);
    assert(g_file_deliveries == 4);
    g_win_visible = true;
    uint64_t rold = insert_req(ctx, 0x4444, 9);
    char pold[128];
    snprintf(pold, sizeof(pold), "%" PRIu64 "\t1\t1\t/tmp/old.gif", rold);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", pold);
    assert(g_file_deliveries == 4);

    /* 8. Missing target / EMOCON_TARGET_INVALID -> manual fallback only (0 direct URL commits) */
    uint64_t rinv_u = insert_req(ctx, EMOCON_TARGET_INVALID, 10);
    char pinv_u[128];
    snprintf(pinv_u, sizeof(pinv_u), "%" PRIu64 "\t0\thttps://media.giphy.com/no-inject.gif", rinv_u);
    send_resp(ctx, "GIF_DELIVER_URL_TRACKED", pinv_u);
    assert(g_url_commits == 1);
    uint64_t rinv = insert_req(ctx, EMOCON_TARGET_INVALID, 10);
    char pinv[128];
    snprintf(pinv, sizeof(pinv), "%" PRIu64 "\t0\t1\t/tmp/inv.gif", rinv);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", pinv);
    assert(g_file_deliveries == 5 && g_last_has_tok && g_last_tok == EMOCON_TARGET_INVALID);

    /* 9. Bounded request-map eviction (>64 entries) -> oldest evicted, no retargeting */
    uint64_t r_first = insert_req(ctx, 0x5555, 10);
    for (int i = 0; i < 70; i++) insert_req(ctx, (uint64_t)(0x6000 + i), 10);
    assert(g_hash_table_size(ctx->gif_dl_targets) <= 64);
    char pfirst[128];
    snprintf(pfirst, sizeof(pfirst), "%" PRIu64 "\t1\t1\t/tmp/evicted.gif", r_first);
    send_resp(ctx, "GIF_DELIVER_FILE_TRACKED", pfirst);
    assert(g_file_deliveries == 5);

    /* 10. Oversized transport command rejected (NEVER truncated) + req_id released;
     * 65,535 / 65,536 / 65,537 / 80,000-byte ADDSNIP transfers 100% lossless via next_cmd_len! */
    uint64_t rov = insert_req(ctx, 0x7777, 10);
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

    GString *over1m = g_string_new("ADDSNIP\tTooBig\tWork\t\t");
    g_string_set_size(over1m, EMOCON_MAX_CMD_BYTES + 100);
    memset(over1m->str + 21, 'B', EMOCON_MAX_CMD_BYTES + 79);
    over1m->str[EMOCON_MAX_CMD_BYTES + 99] = '\0';
    emocon_queue_cmd(ctx, over1m->str);
    uint8_t *bigcap = (uint8_t *)g_malloc(EMOCON_MAX_CMD_BYTES + 256);
    assert(emocon_host_take_cmd((uint64_t)(uintptr_t)ctx, bigcap, EMOCON_MAX_CMD_BYTES + 256) == 0);
    g_free(bigcap);
    g_string_free(over1m, TRUE);

    g_hash_table_destroy(ctx->gif_dl_targets);
    g_queue_clear_full(&ctx->cmd_queue, g_free);
    g_free(ctx);
    printf("ok: all 10 production-C tracked-response + lossless command transport cases passed!\n");
    return 0;
}
