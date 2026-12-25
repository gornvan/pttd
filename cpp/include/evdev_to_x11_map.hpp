#pragma once

#include <optional>

/// Map an evdev EV_KEY code to an X11 pointer button number (XRecord).
std::optional<int> evdevCodeToX11MouseButton(int evdevCode);

/// Map an evdev EV_KEY keyboard code (KEY_*) to an X11 keycode (XRecord): code + 8, if it fits in 8..255.
std::optional<int> evdevCodeToX11Keycode(int evdevCode);
