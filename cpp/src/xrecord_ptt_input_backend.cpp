#include "config_manager.hpp"

#include <QDebug>

#include "evdev_codes.hpp"
#include "evdev_to_x11_map.hpp"
#include "xrecord_ptt_input_backend.hpp"

#include <QProcessEnvironment>

XRecordPttInputBackend::XRecordPttInputBackend() = default;

XRecordPttInputBackend::~XRecordPttInputBackend() {
    stop();
}

bool XRecordPttInputBackend::loadBindingsFromConfig(const AppConfig &config, const Callback &onPress,
                                                    const Callback &onRelease) {
    anyBinding_ = false;

    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (env.value(QStringLiteral("XDG_SESSION_TYPE")) == QLatin1String("wayland") ||
        env.contains(QStringLiteral("WAYLAND_DISPLAY"))) {
        qWarning() << "XRecord: this looks like a Wayland session. XRecord only sees input that the compositor"
                   << "delivers to X11 (XWayland) windows, so keys/buttons pressed while a native Wayland window"
                   << "has focus will be missed. For reliable global input use the evdev backend"
                   << "(add your user to the 'input' group).";
    }

    for (const QString &token : config.bindPtt) {
        const std::optional<int> code = evdevCodeFromToken(token);
        if (!code) {
            qWarning() << "Invalid BIND_PTT token (XRecord):" << token;
            continue;
        }
        bindFromEvdevCode(*code, onPress, onRelease);
    }
    return anyBinding_;
}

QString XRecordPttInputBackend::backendName() const {
    return QStringLiteral("xrecord");
}

bool XRecordPttInputBackend::start() {
    return anyBinding_;
}

void XRecordPttInputBackend::stop() {
    mouseBinder_.stop();
    keyboardBinder_.stop();
}

void XRecordPttInputBackend::bindFromEvdevCode(int evdevCode, const Callback &onPress,
                                               const Callback &onRelease) {
    if (isEvdevButtonCode(evdevCode)) {
        const std::optional<int> xButton = evdevCodeToX11MouseButton(evdevCode);
        if (!xButton) {
            qWarning() << "No X11 mapping for evdev button code" << evdevCode;
            return;
        }
        qWarning() << "XRecord: mapping evdev button code" << evdevCode << "-> X11 button" << *xButton;
        mouseBinder_.bind(*xButton, onPress, onRelease);
        anyBinding_ = true;
        return;
    }

    if (isEvdevKeyCode(evdevCode)) {
        const std::optional<int> keycode = evdevCodeToX11Keycode(evdevCode);
        if (!keycode) {
            qWarning() << "No X11 keycode for evdev key code" << evdevCode
                       << "(X11 keycodes stop at 255, so evdev codes above 247 cannot be bound via XRecord)";
            return;
        }
        qWarning() << "XRecord: mapping evdev key code" << evdevCode << "-> X11 keycode" << *keycode;
        keyboardBinder_.bind(*keycode, onPress, onRelease);
        anyBinding_ = true;
        return;
    }

    qWarning() << "Unknown evdev code for XRecord binding:" << evdevCode;
}

