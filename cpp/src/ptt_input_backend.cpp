#include "config_manager.hpp"

#include <QDBusConnection>
#include <QDebug>
#include <QStringList>

#include "evdev_codes.hpp"
#include "evdev_ptt_input_backend.hpp"
#include "portal_detector.hpp"
#include "portal_ptt_input_backend.hpp"
#include "ptt_input_backend.hpp"
#include "xrecord_ptt_input_backend.hpp"

namespace {

std::unique_ptr<PttInputBackend> tryBackend(std::unique_ptr<PttInputBackend> backend, const AppConfig &config,
                                            const PttInputBackend::Callback &onPress,
                                            const PttInputBackend::Callback &onRelease) {
    if (!backend->loadBindingsFromConfig(config, onPress, onRelease)) {
        qInfo() << "PTT backend" << backend->backendName() << "has no usable bindings from config";
        return nullptr;
    }
    if (!backend->start()) {
        qInfo() << "PTT backend" << backend->backendName() << "failed to start";
        backend->stop();
        return nullptr;
    }
    return backend;
}

std::unique_ptr<PttInputBackend> tryEvdev(const AppConfig &config, const PttInputBackend::Callback &onPress,
                                          const PttInputBackend::Callback &onRelease) {
    return tryBackend(std::make_unique<EvdevPttInputBackend>(), config, onPress, onRelease);
}

std::unique_ptr<PttInputBackend> tryXRecord(const AppConfig &config, const PttInputBackend::Callback &onPress,
                                            const PttInputBackend::Callback &onRelease) {
    qInfo() << "Trying XRecord PTT backend (requires X11 session and DISPLAY)";

    if (qEnvironmentVariable("DISPLAY").isEmpty()) {
        qWarning() << "DISPLAY is not set; XRecord backend unavailable";
        return nullptr;
    }
    return tryBackend(std::make_unique<XRecordPttInputBackend>(), config, onPress, onRelease);
}

std::unique_ptr<PttInputBackend> tryEvdevThenXRecord(const AppConfig &config,
                                                     const PttInputBackend::Callback &onPress,
                                                     const PttInputBackend::Callback &onRelease) {
    if (auto evdev = tryEvdev(config, onPress, onRelease)) {
        return evdev;
    }
    return tryXRecord(config, onPress, onRelease);
}

bool isMouseToken(const QString &token) {
    const std::optional<int> code = evdevCodeFromToken(token);
    return code && isEvdevButtonCode(*code);
}

// Runs several already-started backends as one.
class CompositePttInputBackend : public PttInputBackend {
public:
    explicit CompositePttInputBackend(std::vector<std::unique_ptr<PttInputBackend>> parts)
        : parts_(std::move(parts)) {}
    ~CompositePttInputBackend() override { stop(); }

    bool loadBindingsFromConfig(const AppConfig &, const Callback &, const Callback &) override { return true; }
    bool start() override { return true; }
    void stop() override {
        for (auto &part : parts_) {
            part->stop();
        }
    }
    QString backendName() const override {
        QStringList names;
        for (const auto &part : parts_) {
            names << part->backendName();
        }
        return names.join(QLatin1Char('+'));
    }

private:
    std::vector<std::unique_ptr<PttInputBackend>> parts_;
};

// The portal only carries keyboard shortcuts. Mouse buttons from BIND_PTT go to evdev / XRecord as a
// best-effort companion, so a configured mouse button keeps working where the system allows it.
std::unique_ptr<PttInputBackend> addMouseCompanion(std::unique_ptr<PttInputBackend> portal, const AppConfig &config,
                                                   const PttInputBackend::Callback &onPress,
                                                   const PttInputBackend::Callback &onRelease) {
    AppConfig mouseConfig = config;
    mouseConfig.bindPtt.clear();
    bool hasKeyTokens = false;
    for (const QString &token : config.bindPtt) {
        if (isMouseToken(token)) {
            mouseConfig.bindPtt.append(token);
        } else {
            hasKeyTokens = true;
        }
    }
    if (hasKeyTokens) {
        qInfo() << "Portal backend active: keyboard keys in BIND_PTT are ignored; the shortcut is chosen in the"
                << "desktop's shortcut settings (optionally suggested with PORTAL_TRIGGERS).";
    }
    if (mouseConfig.bindPtt.isEmpty()) {
        return portal;
    }

    qInfo().noquote() << "The portal cannot bind mouse buttons; trying evdev/XRecord for"
                      << mouseConfig.bindPtt.join(QStringLiteral(", "));
    std::unique_ptr<PttInputBackend> mouse = tryEvdevThenXRecord(mouseConfig, onPress, onRelease);
    if (!mouse) {
        qWarning() << "Mouse button binding unavailable (evdev needs the 'input' group; XRecord only sees X11"
                   << "windows). Keyboard shortcut via the portal still works.";
        return portal;
    }
    std::vector<std::unique_ptr<PttInputBackend>> parts;
    parts.push_back(std::move(portal));
    parts.push_back(std::move(mouse));
    return std::make_unique<CompositePttInputBackend>(std::move(parts));
}

std::unique_ptr<PttInputBackend> tryPortal(const AppConfig &config, const PttInputBackend::Callback &onPress,
                                           const PttInputBackend::Callback &onRelease) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    // Must come before any other portal call on this connection (see portal_detector.hpp).
    registerWithPortalAsHostApp(bus);

    const PortalAvailability availability = detectGlobalShortcutsPortal(bus);
    if (!availability.available) {
        qInfo() << "XDG GlobalShortcuts portal not available:" << availability.reason;
        return nullptr;
    }
    qInfo() << "XDG GlobalShortcuts portal available (interface version" << availability.version << ")";

    auto portal = tryBackend(std::make_unique<PortalPttInputBackend>(), config, onPress, onRelease);
    if (!portal) {
        return nullptr;
    }
    return addMouseCompanion(std::move(portal), config, onPress, onRelease);
}

} // namespace

std::unique_ptr<PttInputBackend> createPttInputBackend(const AppConfig &config,
                                                       const PttInputBackend::Callback &onPress,
                                                       const PttInputBackend::Callback &onRelease) {
    const QString mode = config.pttBackend;

    if (mode == QLatin1String("portal")) {
        return tryPortal(config, onPress, onRelease);
    }
    if (mode == QLatin1String("evdev")) {
        return tryEvdev(config, onPress, onRelease);
    }
    if (mode == QLatin1String("xrecord")) {
        return tryXRecord(config, onPress, onRelease);
    }

    // auto: the portal is preferred (no elevated input access, works on Wayland); then evdev; then XRecord.
    if (auto portal = tryPortal(config, onPress, onRelease)) {
        return portal;
    }
    return tryEvdevThenXRecord(config, onPress, onRelease);
}
