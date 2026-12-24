#ifndef EMOCON_X11_H
#define EMOCON_X11_H

#include <stdbool.h>
#include <stdint.h>

void emocon_x11_set_window_states(unsigned long xid, bool above, bool sticky);
void emocon_x11_set_accept_input(unsigned long xid, bool accept);
void emocon_x11_activate_window(unsigned long xid, unsigned long timestamp);
void emocon_x11_set_position_hint(unsigned long xid, int x, int y, int w, int h, int min_w, int min_h);
void emocon_x11_move_window(unsigned long xid, int x, int y);
void emocon_x11_resize_window(unsigned long xid, int w, int h);
bool emocon_x11_get_window_pos(unsigned long xid, int *out_x, int *out_y);
bool emocon_x11_get_pointer_pos(int *out_x, int *out_y);
bool emocon_x11_withdraw_window(unsigned long xid);
void emocon_x11_map_no_focus(unsigned long xid, bool above, bool sticky, bool has_pos, int x, int y, int w, int h);

#endif
