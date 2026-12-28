#ifndef EMOCON_IBUS_H
#define EMOCON_IBUS_H

#include <stdbool.h>

bool emocon_ibus_init(void);
bool emocon_ibus_commit(const char *utf8_text);
bool emocon_ibus_has_pending(void);
void emocon_ibus_restore_sync(void);
bool emocon_bridge_focus_last(void);
bool emocon_bridge_paste_clipboard(void);
bool emocon_bridge_get_pointer_monitor(int *px, int *py, int *mx, int *my, int *mw, int *mh);

#endif
