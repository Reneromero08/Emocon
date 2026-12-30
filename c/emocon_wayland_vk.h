#ifndef EMOCON_WAYLAND_VK_H
#define EMOCON_WAYLAND_VK_H

#include <stdbool.h>

/* Side-effect-free probe: true iff WAYLAND_DISPLAY is set and the compositor exposes
 * both wl_seat and zwp_virtual_keyboard_manager_v1 (e.g. Hyprland, Sway, River, Niri, Wayfire). */
bool emocon_wayland_vk_probe(void);

/* Directly type UTF-8 text via zwp_virtual_keyboard_v1 using a transient dynamic XKB keymap.
 * Returns true if every codepoint was dispatched and acknowledged by the compositor. */
bool emocon_wayland_vk_type_utf8(const char *utf8_text);

/* Emit a synthetic Ctrl+V shortcut via zwp_virtual_keyboard_v1 for automated image/GIF paste. */
bool emocon_wayland_vk_paste_ctrl_v(void);

#endif
