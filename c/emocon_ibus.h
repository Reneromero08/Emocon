#ifndef EMOCON_IBUS_H
#define EMOCON_IBUS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static inline bool emocon_delivery_disabled_for_test(void) {
    const char *value = getenv("EMOCON_NO_DELIVER");
    return value && *value && strcmp(value, "0") != 0;
}

/* Sentinel target token returned when the window tracker/bridge explicitly confirmed that
 * the user's intended target window disappeared or could not be focused (PROHIBITS fallback
 * automatic delivery, whereas 0 means untracked / no bridge available). */
#define EMOCON_TARGET_INVALID UINT64_MAX

typedef void (*EmoconIbusFailFn)(const char *text, void *user_data);

bool emocon_ibus_init(void);
bool emocon_ibus_probe_readonly(void);
void emocon_ibus_set_fail_cb(EmoconIbusFailFn cb, void *user_data);
bool emocon_ibus_commit(const char *utf8_text);
/* Returns: 1 = committed directly, 0 = backend unavailable (safe for fallback),
 * -1 = intended target changed/disappeared (MUST NOT fall through to IBus!). */
int emocon_ibus_commit_for_target(const char *utf8_text, uint64_t target_token);
bool emocon_ibus_has_pending(void);
void emocon_ibus_restore_sync(void);
uint64_t emocon_bridge_capture_target(void);
uint64_t emocon_bridge_peek_target(void);
uint64_t emocon_bridge_capture_online_target(void);
bool emocon_bridge_focus_last(void);
bool emocon_bridge_copy_selection(void);
bool emocon_bridge_paste_clipboard(void);
bool emocon_bridge_paste_clipboard_for_target(uint64_t target_token);
bool emocon_bridge_is_legacy(void);
bool emocon_bridge_wayland_vk_ready(void);
bool emocon_bridge_wayland_vk_direct_active(void);
int emocon_bridge_hotkey_status(void);
bool emocon_bridge_get_pointer_monitor(int *px, int *py, int *mx, int *my, int *mw, int *mh);

#endif
