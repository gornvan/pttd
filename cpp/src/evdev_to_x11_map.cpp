#include "evdev_to_x11_map.hpp"

#include "evdev_codes.hpp"

#include <linux/input-event-codes.h>

#include <QHash>

namespace {

QHash<int, int> buildEvdevToXButton() {
    QHash<int, int> map;
    map.insert(BTN_LEFT, 1);
    map.insert(BTN_MIDDLE, 2);
    map.insert(BTN_RIGHT, 3);
    map.insert(BTN_SIDE, 8);
    map.insert(BTN_EXTRA, 9);
    map.insert(BTN_FORWARD, 9);
    map.insert(BTN_BACK, 8);
    map.insert(BTN_TASK, 10);
    return map;
}

} // namespace

std::optional<int> evdevCodeToX11MouseButton(int evdevCode) {
    if (!isEvdevButtonCode(evdevCode)) {
        return std::nullopt;
    }
    static const QHash<int, int> table = buildEvdevToXButton();
    const auto it = table.constFind(evdevCode);
    if (it != table.constEnd()) {
        return *it;
    }
    return std::nullopt;
}

std::optional<int> evdevCodeToX11Keycode(int evdevCode) {
    if (!isEvdevKeyCode(evdevCode)) {
        return std::nullopt;
    }
    // With the standard X.Org keyboard map ("evdev" keycodes, used by the evdev and libinput
    // drivers and by XWayland) the X11 keycode is the Linux event code plus 8. This identifies
    // the physical key, like the evdev backend does, independent of layout.
    constexpr int kEvdevToX11KeycodeOffset = 8;
    constexpr int kMaxX11Keycode = 255;
    const int keycode = evdevCode + kEvdevToX11KeycodeOffset;
    if (keycode > kMaxX11Keycode) {
        return std::nullopt;
    }
    return keycode;
}
