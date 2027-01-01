#include "emocon_ibus.h"
#include "emocon_wayland_vk.h"

#include <gio/gio.h>
#include <glob.h>
#include <ibus.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EMOCON_ENGINE_NAME "emocon-commit"
#define EMOCON_COMP_NAME "io.github.reneromero08.Emocon.IBus"
#define BRIDGE_BUS "io.github.reneromero08.Emocon.Bridge"
#define BRIDGE_PATH "/io/github/reneromero08/Emocon/Bridge"
#define BRIDGE_IFACE "io.github.reneromero08.Emocon.Bridge"

static IBusBus *g_bus = NULL;
static IBusFactory *g_factory = NULL;
static IBusEngine *g_active_engine = NULL;
static GDBusConnection *g_session_bus = NULL;
static GQueue g_queue = G_QUEUE_INIT;
static char g_prev_engine[128] = {0};
static bool g_prev_engine_loaded = false;
static bool g_prev_engine_valid = false;
static bool g_engine_active_or_pending = false;
static bool g_restore_in_flight = false;
static guint g_restore_id = 0;
static guint g_queue_expire_id = 0;
static guint g_commit_gen = 0;
static guint g_restore_gen = 0;
static EmoconIbusFailFn g_fail_cb = NULL;
static void *g_fail_user_data = NULL;

static void on_restore_engine_done(GObject *src, GAsyncResult *res, gpointer user_data) {
    guint gen = GPOINTER_TO_UINT(user_data);
    GError *err = NULL;
    gboolean ok = ibus_bus_set_global_engine_async_finish(IBUS_BUS(src), res, &err);
    if (err) g_error_free(err);
    if (gen != g_restore_gen) return;
    g_restore_in_flight = false;
    if (ok) {
        g_engine_active_or_pending = false;
    } else if (g_bus && ibus_bus_is_connected(g_bus) && g_prev_engine_valid && g_prev_engine[0]) {
        /* Async restore failed: retry synchronously so the user is never stranded on emocon-commit. */
        if (ibus_bus_set_global_engine(g_bus, g_prev_engine)) {
            g_engine_active_or_pending = false;
        }
    }
}

static void request_restore_prev_async(void) {
    g_active_engine = NULL;
    if (g_bus && ibus_bus_is_connected(g_bus) && g_prev_engine_valid && g_prev_engine[0]) {
        g_restore_in_flight = true;
        g_restore_gen++;
        ibus_bus_set_global_engine_async(
            g_bus, g_prev_engine, -1, NULL,
            on_restore_engine_done, GUINT_TO_POINTER(g_restore_gen));
    } else {
        g_engine_active_or_pending = false;
        g_restore_in_flight = false;
    }
}

void emocon_ibus_set_fail_cb(EmoconIbusFailFn cb, void *user_data) {
    g_fail_cb = cb;
    g_fail_user_data = user_data;
}

typedef struct {
    char *text;
    uint64_t target_token;
} IbusQueuedItem;

static void queued_item_free(IbusQueuedItem *item) {
    if (!item) return;
    g_free(item->text);
    g_free(item);
}

static char *drain_queue_joined(void) {
    if (g_queue_is_empty(&g_queue)) return NULL;
    GString *joined = g_string_new("");
    while (!g_queue_is_empty(&g_queue)) {
        IbusQueuedItem *item = (IbusQueuedItem *)g_queue_pop_head(&g_queue);
        if (item) {
            if (item->text) g_string_append(joined, item->text);
            queued_item_free(item);
        }
    }
    if (joined->len == 0) {
        g_string_free(joined, TRUE);
        return NULL;
    }
    return g_string_free(joined, FALSE);
}

static void fail_pending_queue(void) {
    if (g_queue_expire_id) {
        g_source_remove(g_queue_expire_id);
        g_queue_expire_id = 0;
    }
    char *undelivered = drain_queue_joined();
    if (g_engine_active_or_pending && !g_restore_id && !g_restore_in_flight) {
        request_restore_prev_async();
    }
    if (undelivered) {
        if (g_fail_cb) {
            g_fail_cb(undelivered, g_fail_user_data);
        }
        g_free(undelivered);
    }
}

static void on_set_global_engine_done(GObject *source, GAsyncResult *res, gpointer user_data) {
    guint tx_gen = GPOINTER_TO_UINT(user_data);
    GError *err = NULL;
    gboolean ok = ibus_bus_set_global_engine_async_finish(IBUS_BUS(source), res, &err);
    if (err) {
        g_error_free(err);
    }
    /* Ignore stale async completion callbacks belonging to an older commit transaction */
    if (!ok && tx_gen == g_commit_gen && !g_queue_is_empty(&g_queue)) {
        fail_pending_queue();
    }
}

static GDBusConnection *get_session_bus(void) {
    if (emocon_delivery_disabled_for_test()) return NULL;
    if (g_session_bus && !g_dbus_connection_is_closed(g_session_bus)) {
        return g_session_bus;
    }
    if (g_session_bus) {
        g_object_unref(g_session_bus);
        g_session_bus = NULL;
    }
    GError *err = NULL;
    g_session_bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (err) {
        g_error_free(err);
        g_session_bus = NULL;
    }
    return g_session_bus;
}

static bool g_bridge_legacy_detected = false;
static bool g_bridge_legacy_warned = false;

static bool is_bridge_absent_error(const GError *err) {
    return err && (g_error_matches(err, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)
                   || g_error_matches(err, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER));
}

static void note_bridge_legacy_if_unknown(const GError *err) {
    if (err && g_error_matches(err, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD)) {
        g_bridge_legacy_detected = true;
        if (!g_bridge_legacy_warned) {
            g_bridge_legacy_warned = true;
            fprintf(stderr,
                "emocon: outdated GNOME bridge is loaded without target verification; "
                "automatic typing/pasting disabled (falling back to clipboard). "
                "Log out and back in or re-enable the extension to activate the update.\n");
        }
    }
}

bool emocon_bridge_is_legacy(void) {
    return g_bridge_legacy_detected;
}

/* Verifies that a captured GNOME Wayland target window still owns focus immediately before
 * committing queued text through IBus (returns true when untracked/non-GNOME token == 0). */
static bool bridge_verify_target_active(uint64_t target_token) {
    if (target_token == 0) return true;
    if (target_token == EMOCON_TARGET_INVALID) return false;
    if (!getenv("WAYLAND_DISPLAY")) return true;
    GDBusConnection *conn = get_session_bus();
    if (!conn) return false;
    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        conn, BRIDGE_BUS, BRIDGE_PATH, BRIDGE_IFACE, "VerifyTargetActive",
        g_variant_new("(t)", (guint64)target_token), G_VARIANT_TYPE("(b)"),
        G_DBUS_CALL_FLAGS_NONE, 150, NULL, &err);
    if (!err && res) {
        gboolean active = FALSE;
        g_variant_get(res, "(b)", &active);
        g_variant_unref(res);
        return active ? true : false;
    }
    if (err) g_error_free(err);
    return false;
}

/* Returns: 1 = committed via GNOME Wayland text-input-v3,
 *          0 = bridge confirmed absent OR verified intact non-Wayland target (safe for verified IBus),
 *         -1 = session-bus error, target rejected, disappeared, timed out, or legacy bridge (PROHIBIT IBus!). */
static int bridge_insert_text_for_target(const char *utf8_text, uint64_t target_token) {
    if (!getenv("WAYLAND_DISPLAY")) return 0;
    GDBusConnection *conn = get_session_bus();
    if (!conn) return -1;
    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        conn, BRIDGE_BUS, BRIDGE_PATH, BRIDGE_IFACE, "InsertTextForTarget",
        g_variant_new("(st)", utf8_text, (guint64)target_token), G_VARIANT_TYPE("(i)"),
        G_DBUS_CALL_FLAGS_NONE, 1500, NULL, &err);
    if (!err && res) {
        g_bridge_legacy_detected = false;
        gint32 rc = 0;
        g_variant_get(res, "(i)", &rc);
        g_variant_unref(res);
        return (int)rc;
    }
    bool absent = is_bridge_absent_error(err);
    note_bridge_legacy_if_unknown(err);
    if (err) g_error_free(err);
    if (absent) {
        /* Bridge service is confirmed not running (e.g. KDE/Hyprland/Sway Wayland); safe to use IBus. */
        return 0;
    }
    /* Timeout, transport ambiguity, OR legacy pre-reload bridge lacking target-aware InsertTextForTarget:
     * NEVER fall back to target-unaware legacy InsertTextV2 or blind IBus! Escalate to manual clipboard. */
    return -1;
}

static void ensure_wayland_ibus_address(bool force) {
    if (!force && getenv("IBUS_ADDRESS")) return;
    const char *wl = getenv("WAYLAND_DISPLAY");
    const char *home = getenv("HOME");
    if (!wl || !home) return;

    char pat[512];
    for (int f = 0; f < 2; f++) {
        if (f == 0) snprintf(pat, sizeof(pat), "%s/.config/ibus/bus/*-unix-%s", home, wl);
        else snprintf(pat, sizeof(pat), "%s/.config/ibus/bus/*-unix-wayland-%s", home, wl);
        glob_t gl;
        if (glob(pat, 0, NULL, &gl) == 0) {
            for (size_t i = 0; i < gl.gl_pathc; i++) {
                FILE *fp = fopen(gl.gl_pathv[i], "r");
                if (!fp) continue;
                char line[1024];
                while (fgets(line, sizeof(line), fp)) {
                    if (strncmp(line, "IBUS_ADDRESS=", 13) == 0) {
                        char *val = line + 13;
                        size_t len = strlen(val);
                        while (len > 0 && (val[len - 1] == '\n' || val[len - 1] == '\r' || val[len - 1] == '\'' || val[len - 1] == '"')) {
                            val[--len] = '\0';
                        }
                        if (*val == '\'' || *val == '"') val++;
                        if (*val) {
                            setenv("IBUS_ADDRESS", val, 1);
                            fclose(fp);
                            globfree(&gl);
                            return;
                        }
                    }
                }
                fclose(fp);
            }
            globfree(&gl);
        }
    }
}

static gboolean restore_prev_cb(gpointer user_data) {
    (void)user_data;
    g_restore_id = 0;
    if (!g_queue_is_empty(&g_queue)) return G_SOURCE_REMOVE;
    request_restore_prev_async();
    return G_SOURCE_REMOVE;
}

static gboolean expire_queue_cb(gpointer user_data) {
    (void)user_data;
    g_queue_expire_id = 0;
    /* Escalate undelivered queued text after 1.5s to clipboard fallback instead of dropping silently */
    fail_pending_queue();
    return G_SOURCE_REMOVE;
}

static void flush_queue(void) {
    if (!g_active_engine || g_queue_is_empty(&g_queue)) return;
    if (g_queue_expire_id) {
        g_source_remove(g_queue_expire_id);
        g_queue_expire_id = 0;
    }
    GString *rejected = NULL;
    while (!g_queue_is_empty(&g_queue)) {
        IbusQueuedItem *item = (IbusQueuedItem *)g_queue_pop_head(&g_queue);
        if (!item) continue;
        if (item->text) {
            if (bridge_verify_target_active(item->target_token)) {
                IBusText *it = ibus_text_new_from_string(item->text);
                ibus_engine_commit_text(g_active_engine, it);
            } else {
                if (!rejected) rejected = g_string_new("");
                g_string_append(rejected, item->text);
            }
        }
        queued_item_free(item);
    }
    if (rejected) {
        if (g_fail_cb && rejected->len > 0) {
            g_fail_cb(rejected->str, g_fail_user_data);
        }
        g_string_free(rejected, TRUE);
    }
    if (g_restore_id) {
        g_source_remove(g_restore_id);
        g_restore_id = 0;
    }
    g_restore_id = g_timeout_add(200, restore_prev_cb, NULL);
}

static void on_engine_enable(IBusEngine *engine) {
    /* Ignore late engine-enable signals arriving after expiry/restore began. */
    if (!g_engine_active_or_pending || g_restore_in_flight) return;
    g_active_engine = engine;
    flush_queue();
}

static void on_engine_focus_in(IBusEngine *engine) {
    if (!g_engine_active_or_pending || g_restore_in_flight) return;
    g_active_engine = engine;
    flush_queue();
}

static void on_engine_disable(IBusEngine *engine) {
    if (g_active_engine == engine) g_active_engine = NULL;
}

static IBusEngine *on_create_engine(IBusFactory *factory, const gchar *name, gpointer user_data) {
    (void)factory;
    (void)user_data;
    if (g_strcmp0(name, EMOCON_ENGINE_NAME) != 0) return NULL;
    static int seq = 0;
    char path[128];
    snprintf(path, sizeof(path), "/org/freedesktop/IBus/Engine/emocon_%d", ++seq);
    IBusEngine *eng = ibus_engine_new(name, path, ibus_bus_get_connection(g_bus));
    g_signal_connect(eng, "enable", G_CALLBACK(on_engine_enable), NULL);
    g_signal_connect(eng, "focus-in", G_CALLBACK(on_engine_focus_in), NULL);
    g_signal_connect(eng, "disable", G_CALLBACK(on_engine_disable), NULL);
    g_signal_connect(eng, "destroy", G_CALLBACK(on_engine_disable), NULL);
    return eng;
}

bool emocon_ibus_extract_engine_name_from_reply(GVariant *res, char *out, size_t out_cap) {
    if (!res || !out || out_cap == 0) return false;
    out[0] = '\0';
    GVariant *cur = NULL;
    if (g_variant_is_of_type(res, G_VARIANT_TYPE("(v)"))) {
        g_variant_get(res, "(v)", &cur);
    } else {
        cur = g_variant_ref(res);
    }
    /* Properties.Get wraps IBus's GlobalEngine property, which is itself a variant
     * containing the serialized IBusEngineDesc tuple; unwrap nested variant layers. */
    int depth = 0;
    while (cur && g_variant_is_of_type(cur, G_VARIANT_TYPE_VARIANT) && depth < 4) {
        GVariant *next = g_variant_get_variant(cur);
        g_variant_unref(cur);
        cur = next;
        depth++;
    }
    bool captured = false;
    if (cur && g_variant_is_container(cur) && g_variant_n_children(cur) >= 3) {
        GVariant *type_v = g_variant_get_child_value(cur, 0);
        GVariant *name_v = g_variant_get_child_value(cur, 2);
        bool type_ok = (type_v && g_variant_is_of_type(type_v, G_VARIANT_TYPE_STRING)
                        && strcmp(g_variant_get_string(type_v, NULL), "IBusEngineDesc") == 0);
        if (type_ok && name_v && g_variant_is_of_type(name_v, G_VARIANT_TYPE_STRING)) {
            const char *nm = g_variant_get_string(name_v, NULL);
            /* Reject empty, self-engine, or oversized (> out_cap-1) names instead of truncating! */
            if (nm && *nm && strcmp(nm, EMOCON_ENGINE_NAME) != 0 && strlen(nm) < out_cap) {
                snprintf(out, out_cap, "%s", nm);
                captured = true;
            }
        }
        if (type_v) g_variant_unref(type_v);
        if (name_v) g_variant_unref(name_v);
    }
    if (cur) g_variant_unref(cur);
    return captured;
}

bool emocon_ibus_resolve_xkb_engine_from_list(
    GVariant *res, const char *layout, const char *variant, char *out, size_t out_cap)
{
    if (!out || !out_cap) return false;
    out[0] = '\0';
    if (!res || !layout || !*layout) return false;
    const char *want_var = variant ? variant : "";
    g_autofree char *prefix = g_strdup_printf("xkb:%s:%s:", layout, want_var);

    GVariant *arr = NULL;
    if (g_variant_is_of_type(res, G_VARIANT_TYPE("(v)"))) {
        g_variant_get(res, "(v)", &arr);
    } else {
        arr = g_variant_ref(res);
    }
    int depth = 0;
    while (arr && g_variant_is_of_type(arr, G_VARIANT_TYPE_VARIANT) && depth < 4) {
        GVariant *next = g_variant_get_variant(arr);
        g_variant_unref(arr);
        arr = next;
        depth++;
    }
    if (!arr || !g_variant_is_of_type(arr, G_VARIANT_TYPE("av"))) {
        if (arr) g_variant_unref(arr);
        return false;
    }

    bool found = false;
    guint32 best_rank = 0;
    gsize n = g_variant_n_children(arr);
    for (gsize i = 0; i < n; i++) {
        GVariant *cur = g_variant_get_child_value(arr, i);
        int edepth = 0;
        while (cur && g_variant_is_of_type(cur, G_VARIANT_TYPE_VARIANT) && edepth < 4) {
            GVariant *next = g_variant_get_variant(cur);
            g_variant_unref(cur);
            cur = next;
            edepth++;
        }
        if (cur && g_variant_is_of_type(cur, G_VARIANT_TYPE_TUPLE) && g_variant_n_children(cur) >= 15) {
            GVariant *type_v = g_variant_get_child_value(cur, 0);
            GVariant *name_v = g_variant_get_child_value(cur, 2);
            GVariant *lay_v = g_variant_get_child_value(cur, 9);
            GVariant *rank_v = g_variant_get_child_value(cur, 10);
            GVariant *var_v = g_variant_get_child_value(cur, 14);
            if (type_v && g_variant_is_of_type(type_v, G_VARIANT_TYPE_STRING)
                && strcmp(g_variant_get_string(type_v, NULL), "IBusEngineDesc") == 0
                && name_v && g_variant_is_of_type(name_v, G_VARIANT_TYPE_STRING)
                && lay_v && g_variant_is_of_type(lay_v, G_VARIANT_TYPE_STRING)
                && var_v && g_variant_is_of_type(var_v, G_VARIANT_TYPE_STRING)
                && rank_v && g_variant_is_of_type(rank_v, G_VARIANT_TYPE_UINT32)) {
                const char *nm = g_variant_get_string(name_v, NULL);
                const char *lay = g_variant_get_string(lay_v, NULL);
                const char *var = g_variant_get_string(var_v, NULL);
                guint32 rank = g_variant_get_uint32(rank_v);
                if (g_str_has_prefix(nm, prefix) && nm[strlen(prefix)]
                    && strlen(nm) < out_cap
                    && strcmp(lay, layout) == 0
                    && strcmp(var, want_var) == 0
                    && (!found || rank > best_rank)) {
                    snprintf(out, out_cap, "%s", nm);
                    best_rank = rank;
                    found = true;
                }
            }
            if (type_v) g_variant_unref(type_v);
            if (name_v) g_variant_unref(name_v);
            if (lay_v) g_variant_unref(lay_v);
            if (rank_v) g_variant_unref(rank_v);
            if (var_v) g_variant_unref(var_v);
        }
        if (cur) g_variant_unref(cur);
    }
    g_variant_unref(arr);
    return found;
}

/* Only absent settings permit an environment fallback. An ambiguous or
 * malformed configured source must never trigger a switch to another layout. */
typedef enum { SOURCE_ABSENT, SOURCE_INVALID, SOURCE_FOUND } SourceState;

static SourceState extract_active_gnome_input_source(char *out_type, size_t type_cap, char *out_id, size_t id_cap) {
    if (!out_type || !type_cap || !out_id || !id_cap) return SOURCE_INVALID;
    out_type[0] = out_id[0] = '\0';
    g_autofree char *desktop = g_ascii_strdown(g_getenv("XDG_CURRENT_DESKTOP") ? g_getenv("XDG_CURRENT_DESKTOP") : "", -1);
    if (*desktop && !strstr(desktop, "gnome") && !strstr(desktop, "ubuntu")) return SOURCE_ABSENT;
    GSettingsSchemaSource *ssrc = g_settings_schema_source_get_default();
    if (!ssrc) return SOURCE_ABSENT;
    g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(ssrc, "org.gnome.desktop.input-sources", TRUE);
    if (!schema || !g_settings_schema_has_key(schema, "sources")) return SOURCE_ABSENT;
    g_autoptr(GSettings) gs = g_settings_new_full(schema, NULL, NULL);
    g_autoptr(GVariant) sources = g_settings_get_value(gs, "sources");
    if (!g_variant_is_of_type(sources, G_VARIANT_TYPE("a(ss)"))) return SOURCE_INVALID;
    gsize count = g_variant_n_children(sources);
    if (!count) return SOURCE_ABSENT;
    gsize index = count == 1 ? 0 : count;
    if (count > 1 && g_settings_schema_has_key(schema, "mru-sources")) {
        g_autoptr(GVariant) mru = g_settings_get_value(gs, "mru-sources");
        if (g_variant_is_of_type(mru, G_VARIANT_TYPE("a(ss)")) && g_variant_n_children(mru)) {
            g_autoptr(GVariant) active = g_variant_get_child_value(mru, 0);
            for (gsize i = 0; i < count; ++i) {
                g_autoptr(GVariant) source = g_variant_get_child_value(sources, i);
                if (g_variant_equal(active, source)) { index = i; break; }
            }
        }
    }
    if (index == count && g_settings_schema_has_key(schema, "current")) {
        g_autoptr(GVariant) current = g_settings_get_user_value(gs, "current");
        if (current && g_variant_is_of_type(current, G_VARIANT_TYPE_UINT32))
            index = g_variant_get_uint32(current);
    }
    if (index >= count) return SOURCE_INVALID;
    const char *type, *id;
    g_variant_get_child(sources, index, "(&s&s)", &type, &id);
    if (!*type || !*id || strlen(type) >= type_cap || strlen(id) >= id_cap) return SOURCE_INVALID;
    g_strlcpy(out_type, type, type_cap);
    g_strlcpy(out_id, id, id_cap);
    return SOURCE_FOUND;
}

/* On GNOME Wayland with a single XKB layout (default Ubuntu/Fedora/Arch install), Mutter
 * manages the keyboard layout directly and IBus reports "No global engine." until an engine
 * is switched. Resolve the user's real active layout from GNOME GSettings (or XKB_DEFAULT_LAYOUT)
 * and match it against IBus's registered Engines so XWayland apps work for ALL layouts without
 * ever hardcoding or guessing the wrong layout on restore! */
static bool resolve_no_global_engine_fallback(GDBusConnection *conn, char *out, size_t out_cap) {
    if (!conn || !out || out_cap == 0) return false;
    char layout[64] = {0};
    char variant[64] = {0};

    char src_type[32] = {0};
    char src_id[128] = {0};
    SourceState source = extract_active_gnome_input_source(src_type, sizeof(src_type), src_id, sizeof(src_id));
    if (source == SOURCE_INVALID) return false;
    if (source == SOURCE_FOUND) {
        if (strcmp(src_type, "ibus") == 0) {
            if (src_id[0] && strcmp(src_id, EMOCON_ENGINE_NAME) != 0 && strlen(src_id) < out_cap) {
                snprintf(out, out_cap, "%s", src_id);
                return true;
            }
            return false;
        }
        if (strcmp(src_type, "xkb") != 0) return false;
        char *plus = strchr(src_id, '+');
        if (plus) {
            *plus++ = '\0';
            if (!*plus || strchr(plus, '+') || g_strlcpy(variant, plus, sizeof(variant)) >= sizeof(variant))
                return false;
        }
        if (g_strlcpy(layout, src_id, sizeof(layout)) >= sizeof(layout)) return false;
    } else {
        const char *env_l = getenv("XKB_DEFAULT_LAYOUT");
        const char *env_v = getenv("XKB_DEFAULT_VARIANT");
        if (!env_l || strchr(env_l, ',') || g_strlcpy(layout, env_l, sizeof(layout)) >= sizeof(layout))
            return false;
        if (env_v && (strchr(env_v, ',') || g_strlcpy(variant, env_v, sizeof(variant)) >= sizeof(variant)))
            return false;
    }
    if (!layout[0]) return false;

    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        conn,
        "org.freedesktop.IBus",
        "/org/freedesktop/IBus",
        "org.freedesktop.DBus.Properties",
        "Get",
        g_variant_new("(ss)", "org.freedesktop.IBus", "Engines"),
        G_VARIANT_TYPE("(v)"),
        G_DBUS_CALL_FLAGS_NONE,
        300,
        NULL,
        &err);
    if (err) {
        g_error_free(err);
        return false;
    }
    bool ok = false;
    if (res) {
        ok = emocon_ibus_resolve_xkb_engine_from_list(res, layout, variant, out, out_cap);
        g_variant_unref(res);
    }
    return ok;
}

static bool read_prev_engine_silent(void) {
    g_prev_engine_valid = false;
    g_prev_engine[0] = '\0';
    if (!g_bus || !ibus_bus_is_connected(g_bus)) return false;
    GDBusConnection *conn = ibus_bus_get_connection(g_bus);
    if (!conn) return false;
    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        conn,
        "org.freedesktop.IBus",
        "/org/freedesktop/IBus",
        "org.freedesktop.DBus.Properties",
        "Get",
        g_variant_new("(ss)", "org.freedesktop.IBus", "GlobalEngine"),
        G_VARIANT_TYPE("(v)"),
        G_DBUS_CALL_FLAGS_NONE,
        200,
        NULL,
        &err);
    if (err) {
        g_dbus_error_strip_remote_error(err);
        bool no_global = g_error_matches(err, G_DBUS_ERROR, G_DBUS_ERROR_FAILED)
            && (!strcmp(err->message, "No global engine.") || !strcmp(err->message, "No global engine"));
        g_error_free(err);
        if (no_global && resolve_no_global_engine_fallback(conn, g_prev_engine, sizeof(g_prev_engine))) {
            g_prev_engine_valid = true;
            return true;
        }
        return false;
    }
    bool captured = false;
    if (res) {
        captured = emocon_ibus_extract_engine_name_from_reply(res, g_prev_engine, sizeof(g_prev_engine));
        if (captured) {
            g_prev_engine_valid = true;
        }
        g_variant_unref(res);
    }
    return captured;
}

static bool read_ibus_address_file(const char *path, char *out, size_t out_cap) {
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char line[1024];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "IBUS_ADDRESS=", 13) == 0) {
            char *val = line + 13;
            size_t len = strlen(val);
            while (len > 0 && (val[len - 1] == '\n' || val[len - 1] == '\r' || val[len - 1] == '\'' || val[len - 1] == '"')) {
                val[--len] = '\0';
            }
            if (*val == '\'' || *val == '"') val++;
            if (*val) {
                snprintf(out, out_cap, "%s", val);
                found = true;
                break;
            }
        }
    }
    fclose(fp);
    return found;
}

typedef struct {
    GMainLoop *loop;
    GDBusConnection *conn;
} AsyncIbusConnProbe;

static void on_ibus_probe_conn_ready(GObject *src, GAsyncResult *res, gpointer ud) {
    (void)src;
    AsyncIbusConnProbe *p = (AsyncIbusConnProbe *)ud;
    GError *err = NULL;
    p->conn = g_dbus_connection_new_for_address_finish(res, &err);
    if (err) g_error_free(err);
    g_main_loop_quit(p->loop);
}

static gboolean on_ibus_probe_timeout(gpointer ud) {
    g_cancellable_cancel(G_CANCELLABLE(ud));
    return G_SOURCE_REMOVE;
}

static bool probe_dbus_addr_readonly(const char *addr) {
    if (!addr || !*addr) return false;
    /* Bound BOTH connection/auth setup AND the NameHasOwner check to 150ms so a hung IBus socket
     * can never stall --doctor or installer health checks. */
    GMainContext *pctx = g_main_context_new();
    g_main_context_push_thread_default(pctx);
    GCancellable *canc = g_cancellable_new();
    AsyncIbusConnProbe probe = { g_main_loop_new(pctx, FALSE), NULL };
    GSource *tsrc = g_timeout_source_new(150);
    g_source_set_callback(tsrc, on_ibus_probe_timeout, canc, NULL);
    g_source_attach(tsrc, pctx);
    g_dbus_connection_new_for_address(
        addr,
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
        NULL, canc, on_ibus_probe_conn_ready, &probe);
    g_main_loop_run(probe.loop);
    g_source_destroy(tsrc);
    g_source_unref(tsrc);
    g_main_loop_unref(probe.loop);
    g_object_unref(canc);
    g_main_context_pop_thread_default(pctx);
    g_main_context_unref(pctx);

    GDBusConnection *c = probe.conn;
    if (!c || g_dbus_connection_is_closed(c)) {
        if (c) g_object_unref(c);
        return false;
    }
    /* Verify an actual IBus daemon owns org.freedesktop.IBus on this bus (bounded 150ms). */
    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        c,
        "org.freedesktop.DBus",
        "/org/freedesktop/DBus",
        "org.freedesktop.DBus",
        "NameHasOwner",
        g_variant_new("(s)", "org.freedesktop.IBus"),
        G_VARIANT_TYPE("(b)"),
        G_DBUS_CALL_FLAGS_NONE,
        150,
        NULL,
        &err);
    if (err) {
        g_error_free(err);
    }
    gboolean has_owner = FALSE;
    if (res) {
        g_variant_get(res, "(b)", &has_owner);
        g_variant_unref(res);
    }
    g_object_unref(c);
    return has_owner ? true : false;
}

static bool probe_ibus_glob(const char *pattern) {
    glob_t gl;
    if (glob(pattern, 0, NULL, &gl) != 0) return false;
    bool found = false;
    for (size_t i = 0; i < gl.gl_pathc; i++) {
        char addr[1024];
        if (read_ibus_address_file(gl.gl_pathv[i], addr, sizeof(addr)) && probe_dbus_addr_readonly(addr)) {
            found = true;
            break;
        }
    }
    globfree(&gl);
    return found;
}

/* 100% side-effect-free IBus connectivity probe: never calls ibus_bus_new() (which creates/chmods socket dirs). */
bool emocon_ibus_probe_readonly(void) {
    if (emocon_delivery_disabled_for_test()) return false;
    if (g_bus && ibus_bus_is_connected(g_bus)) return true;
    const char *env_addr = getenv("IBUS_ADDRESS");
    if (env_addr && *env_addr && probe_dbus_addr_readonly(env_addr)) return true;

    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char bus_dir[448];
    if (xdg && xdg[0] == '/') {
        snprintf(bus_dir, sizeof(bus_dir), "%s/ibus/bus", xdg);
    } else if (home && home[0] == '/') {
        snprintf(bus_dir, sizeof(bus_dir), "%s/.config/ibus/bus", home);
    } else {
        return false;
    }

    char pat[512];
    const char *wl = getenv("WAYLAND_DISPLAY");
    if (wl && *wl) {
        snprintf(pat, sizeof(pat), "%s/*-unix-%s", bus_dir, wl);
        if (probe_ibus_glob(pat)) return true;
        snprintf(pat, sizeof(pat), "%s/*-unix-wayland-%s", bus_dir, wl);
        if (probe_ibus_glob(pat)) return true;
    }
    const char *disp = getenv("DISPLAY");
    if (disp && *disp) {
        const char *colon = strchr(disp, ':');
        if (colon && colon[1]) {
            char dnum[32];
            size_t n = 0;
            while (colon[1 + n] && colon[1 + n] != '.' && n < sizeof(dnum) - 1) {
                dnum[n] = colon[1 + n];
                n++;
            }
            dnum[n] = '\0';
            if (n > 0) {
                snprintf(pat, sizeof(pat), "%s/*-unix-%s", bus_dir, dnum);
                if (probe_ibus_glob(pat)) return true;
            }
        }
    }
    if (!wl && !disp) {
        snprintf(pat, sizeof(pat), "%s/*", bus_dir);
        return probe_ibus_glob(pat);
    }
    return false;
}

bool emocon_ibus_init(void) {
    if (emocon_delivery_disabled_for_test()) return false;
    if (g_bus && ibus_bus_is_connected(g_bus)) return true;
    ensure_wayland_ibus_address(false);
    ibus_init();
    g_bus = ibus_bus_new();
    if (!g_bus || !ibus_bus_is_connected(g_bus)) {
        if (g_bus) { g_object_unref(g_bus); g_bus = NULL; }
        ensure_wayland_ibus_address(true);
        g_bus = ibus_bus_new();
    }
    if (!g_bus || !ibus_bus_is_connected(g_bus)) {
        if (g_bus) { g_object_unref(g_bus); g_bus = NULL; }
        return false;
    }

    g_factory = ibus_factory_new(ibus_bus_get_connection(g_bus));
    g_signal_connect(g_factory, "create-engine", G_CALLBACK(on_create_engine), NULL);

    IBusComponent *comp = ibus_component_new(
        EMOCON_COMP_NAME, "Emocon", "2.0", "MIT", "Emocon", "", "", "emocon");
    IBusEngineDesc *desc = ibus_engine_desc_new(
        EMOCON_ENGINE_NAME, "Emocon Atomic Commit", "Emocon", "en", "MIT", "Emocon", "", "us");
    ibus_component_add_engine(comp, desc);
    ibus_bus_register_component(g_bus, comp);
    ibus_bus_request_name(g_bus, EMOCON_COMP_NAME, 0);
    if (!g_prev_engine_loaded) {
        read_prev_engine_silent();
        g_prev_engine_loaded = true;
    }
    return true;
}

static bool ibus_daemon_commit(const char *utf8_text, uint64_t target_token) {
    if (!emocon_ibus_init()) return false;
    if (g_restore_in_flight) {
        /* Keep the outstanding async restoration and g_prev_engine intact until acknowledged;
         * escalate overlapping deliveries to clipboard fallback instead of clobbering restore state! */
        return false;
    }
    if (g_restore_id) {
        g_source_remove(g_restore_id);
        g_restore_id = 0;
    }
    if (!g_engine_active_or_pending && !g_active_engine) {
        /* Require a valid previous-engine capture before switching so users are never stranded
         * on emocon-commit without a restorable keyboard layout (escalates cleanly to clipboard). */
        if (!read_prev_engine_silent()) {
            return false;
        }
        g_prev_engine_loaded = true;
    }
    g_engine_active_or_pending = true;
    IbusQueuedItem *item = g_new0(IbusQueuedItem, 1);
    item->text = g_strdup(utf8_text);
    item->target_token = target_token;
    if (g_active_engine) {
        g_queue_push_tail(&g_queue, item);
        flush_queue();
        return true;
    }
    g_commit_gen++;
    guint this_gen = g_commit_gen;
    g_queue_push_tail(&g_queue, item);
    if (g_queue_expire_id) {
        g_source_remove(g_queue_expire_id);
        g_queue_expire_id = 0;
    }
    g_queue_expire_id = g_timeout_add(1500, expire_queue_cb, NULL);
    ibus_bus_set_global_engine_async(g_bus, EMOCON_ENGINE_NAME, -1, NULL, on_set_global_engine_done, GUINT_TO_POINTER(this_gen));
    return true;
}

static bool wayland_vk_direct_enabled(void) {
    const char *v = getenv("EMOCON_WAYLAND_VK_DIRECT");
    if (!v) return false;
    return strcmp(v, "1") == 0 || strcmp(v, "true") == 0 || strcmp(v, "TRUE") == 0;
}

int emocon_ibus_commit_for_target(const char *utf8_text, uint64_t target_token) {
    if (!utf8_text || !*utf8_text) return 0;
    if (target_token == EMOCON_TARGET_INVALID) return -1;
    if (emocon_delivery_disabled_for_test()) return 1;
    /* Fast path on GNOME Wayland: Mutter Clutter.InputMethod.commit (< 3ms, target-verified).
     * If bridge explicitly reports mismatch/timeout/ambiguous legacy false (-1), DO NOT fall through to IBus! */
    int br = bridge_insert_text_for_target(utf8_text, target_token);
    if (br == 1) return 1;
    if (br < 0) return -1;
    if (ibus_daemon_commit(utf8_text, target_token)) return 1;
    /* On non-GNOME wlroots Wayland compositors (Hyprland, Sway, River, Niri, Wayfire), Wayland
     * isolates external window focus from clients; default to safe manual clipboard delivery and
     * allow opt-in direct typing via native zwp_virtual_keyboard_v1 when EMOCON_WAYLAND_VK_DIRECT=1. */
    if (target_token == 0 && getenv("WAYLAND_DISPLAY") && !g_bridge_legacy_detected && wayland_vk_direct_enabled()) {
        if (emocon_wayland_vk_type_utf8(utf8_text)) return 1;
    }
    return 0;
}

bool emocon_ibus_commit(const char *utf8_text) {
    return emocon_ibus_commit_for_target(utf8_text, 0) == 1;
}

bool emocon_ibus_has_pending(void) {
    return !g_queue_is_empty(&g_queue) || g_restore_id != 0 || g_restore_in_flight;
}

void emocon_ibus_restore_sync(void) {
    if (emocon_delivery_disabled_for_test()) return;
    if (g_restore_id) {
        g_source_remove(g_restore_id);
        g_restore_id = 0;
    }
    if (g_queue_expire_id) {
        g_source_remove(g_queue_expire_id);
        g_queue_expire_id = 0;
    }
    char *undelivered = drain_queue_joined();
    if (undelivered) {
        if (g_fail_cb) g_fail_cb(undelivered, g_fail_user_data);
        g_free(undelivered);
    }
    if (!g_engine_active_or_pending && !g_restore_in_flight) return;
    g_restore_gen++;
    g_restore_in_flight = false;
    g_active_engine = NULL;
    g_engine_active_or_pending = false;
    if (!g_bus || !ibus_bus_is_connected(g_bus)) return;
    if (g_prev_engine_valid && g_prev_engine[0]) {
        ibus_bus_set_global_engine(g_bus, g_prev_engine);
    }
}

static uint64_t bridge_capture_method(const char *method_name) {
    if (emocon_delivery_disabled_for_test()) return 0;
    if (!getenv("WAYLAND_DISPLAY")) return 0;
    GDBusConnection *conn = get_session_bus();
    if (!conn) return EMOCON_TARGET_INVALID;
    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        conn, BRIDGE_BUS, BRIDGE_PATH, BRIDGE_IFACE, method_name,
        NULL, G_VARIANT_TYPE("(t)"), G_DBUS_CALL_FLAGS_NONE, 150, NULL, &err);
    if (!err && res) {
        g_bridge_legacy_detected = false;
        guint64 tok = 0;
        g_variant_get(res, "(t)", &tok);
        g_variant_unref(res);
        /* Bridge is live: tok == 0 means the user's intended target disappeared/cannot be focused! */
        return (tok != 0) ? (uint64_t)tok : EMOCON_TARGET_INVALID;
    }
    bool absent = is_bridge_absent_error(err);
    note_bridge_legacy_if_unknown(err);
    if (err) g_error_free(err);
    if (absent) {
        return 0;
    }
    /* Timeout, transport ambiguity, OR legacy pre-reload bridge lacking target-aware capture:
     * NEVER manufacture a token or downgrade to unrestricted token 0! */
    return EMOCON_TARGET_INVALID;
}

uint64_t emocon_bridge_capture_target(void) {
    return bridge_capture_method("CaptureAndFocusTarget");
}

uint64_t emocon_bridge_peek_target(void) {
    return bridge_capture_method("CaptureTarget");
}

uint64_t emocon_bridge_capture_online_target(void) {
    uint64_t tok = emocon_bridge_peek_target();
    return (tok == 0) ? EMOCON_TARGET_INVALID : tok;
}

bool emocon_bridge_focus_last(void) {
    if (emocon_delivery_disabled_for_test()) return false;
    if (!getenv("WAYLAND_DISPLAY")) return false;
    GDBusConnection *conn = get_session_bus();
    if (!conn) return false;
    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        conn, BRIDGE_BUS, BRIDGE_PATH, BRIDGE_IFACE, "FocusLastWindow",
        NULL, G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 150, NULL, &err);
    if (err) {
        g_error_free(err);
        return false;
    }
    gboolean ok = FALSE;
    if (res) {
        g_variant_get(res, "(b)", &ok);
        g_variant_unref(res);
    }
    return ok ? true : false;
}

bool emocon_bridge_paste_clipboard_for_target(uint64_t target_token) {
    if (emocon_delivery_disabled_for_test()) return false;
    if (target_token == EMOCON_TARGET_INVALID) return false;
    if (!getenv("WAYLAND_DISPLAY")) return false;
    if (target_token == 0) {
        /* Opt-in non-GNOME Wayland (bridge absent, never legacy, EMOCON_WAYLAND_VK_DIRECT=1):
         * use native wlroots zwp_virtual_keyboard_v1 Ctrl+V when supported by the compositor. */
        if (!g_bridge_legacy_detected && wayland_vk_direct_enabled() && emocon_wayland_vk_paste_ctrl_v()) {
            return true;
        }
        return false;
    }
    GDBusConnection *conn = get_session_bus();
    if (!conn) return false;
    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        conn, BRIDGE_BUS, BRIDGE_PATH, BRIDGE_IFACE, "PasteClipboardForTarget",
        g_variant_new("(t)", (guint64)target_token), G_VARIANT_TYPE("(b)"),
        G_DBUS_CALL_FLAGS_NONE, 1500, NULL, &err);
    if (!err && res) {
        g_bridge_legacy_detected = false;
        gboolean ok = FALSE;
        g_variant_get(res, "(b)", &ok);
        g_variant_unref(res);
        return ok ? true : false;
    }
    note_bridge_legacy_if_unknown(err);
    if (err) g_error_free(err);
    /* Never fall back to target-unaware legacy PasteClipboard() — leave on clipboard for manual paste. */
    return false;
}

bool emocon_bridge_wayland_vk_ready(void) {
    if (emocon_delivery_disabled_for_test()) return false;
    return emocon_wayland_vk_probe();
}

bool emocon_bridge_wayland_vk_direct_active(void) {
    if (emocon_delivery_disabled_for_test()) return false;
    return wayland_vk_direct_enabled() && emocon_wayland_vk_probe();
}

bool emocon_bridge_copy_selection(void) {
    if (emocon_delivery_disabled_for_test()) return false;
    if (!getenv("WAYLAND_DISPLAY")) return false;
    GDBusConnection *conn = get_session_bus();
    if (!conn) return false;
    // Optional even on target-aware bridges. Failure arms manual copy.
    GVariant *res = g_dbus_connection_call_sync(
        conn, BRIDGE_BUS, BRIDGE_PATH, BRIDGE_IFACE, "CopySelection",
        NULL, G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 500, NULL, NULL);
    if (!res) return false;
    gboolean ok = FALSE;
    g_variant_get(res, "(b)", &ok);
    g_variant_unref(res);
    return ok != FALSE;
}

bool emocon_bridge_paste_clipboard(void) {
    if (emocon_delivery_disabled_for_test()) return false;
    if (!getenv("WAYLAND_DISPLAY")) return false;
    GDBusConnection *conn = get_session_bus();
    if (!conn) return false;
    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        conn, BRIDGE_BUS, BRIDGE_PATH, BRIDGE_IFACE, "PasteClipboard",
        NULL, G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 1500, NULL, &err);
    if (err) {
        g_error_free(err);
        return false;
    }
    gboolean ok = FALSE;
    if (res) {
        g_variant_get(res, "(b)", &ok);
        g_variant_unref(res);
    }
    return ok ? true : false;
}

int emocon_bridge_hotkey_status(void) {
    return 0;
}

bool emocon_bridge_get_pointer_monitor(int *px, int *py, int *mx, int *my, int *mw, int *mh) {
    if (!getenv("WAYLAND_DISPLAY")) return false;
    GDBusConnection *conn = get_session_bus();
    if (!conn) return false;
    GError *err = NULL;
    GVariant *res = g_dbus_connection_call_sync(
        conn, BRIDGE_BUS, BRIDGE_PATH, BRIDGE_IFACE, "GetPointerMonitor",
        NULL, G_VARIANT_TYPE("(iiiiii)"), G_DBUS_CALL_FLAGS_NONE, 150, NULL, &err);
    if (err) {
        g_error_free(err);
        return false;
    }
    if (res) {
        gint32 a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
        g_variant_get(res, "(iiiiii)", &a, &b, &c, &d, &e, &f);
        g_variant_unref(res);
        if (e > 0 && f > 0) {
            if (px) *px = a;
            if (py) *py = b;
            if (mx) *mx = c;
            if (my) *my = d;
            if (mw) *mw = e;
            if (mh) *mh = f;
            return true;
        }
    }
    return false;
}
