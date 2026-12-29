#ifndef EMOCON_IBUS_H
#define EMOCON_IBUS_H

#include <stdbool.h>

typedef void (*EmoconIbusFailFn)(const char *text, void *user_data);

bool emocon_ibus_init(void);
bool emocon_ibus_probe_readonly(void);
void emocon_ibus_set_fail_cb(EmoconIbusFailFn cb, void *user_data);
bool emocon_ibus_commit(const char *utf8_text);
bool emocon_ibus_has_pending(void);
void emocon_ibus_restore_sync(void);
bool emocon_bridge_focus_last(void);
bool emocon_bridge_paste_clipboard(void);
bool emocon_bridge_get_pointer_monitor(int *px, int *py, int *mx, int *my, int *mw, int *mh);

#endif
