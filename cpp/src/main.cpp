#include <QApplication>
#include <QCoreApplication>
#include <QDBusConnection>
#include <cstdio>
#include <cstring>
#include <QDateTime>
#include <QDebug>
#include <QMetaObject>
#include <QProcess>
#include <QTimer>
#include <atomic>
#include <memory>

#include <X11/Xlib.h>

#include "app_identity.hpp"
#include "binding_cleaner.hpp"
#include "config_manager.hpp"
#include "ptt_input_backend.hpp"
#include "pulseaudio_controller.hpp"
#include "sound_controller.hpp"
#include "tray_icon_manager.hpp"

namespace {

void openConfigFile(const QString &path) {
    const QList<QStringList> candidates = {
        {"xdg-open", path},
        {"gio", "open", path},
        {"flatpak-spawn", "--host", "xdg-open", path},
    };

    for (const QStringList &cmd : candidates) {
        if (cmd.isEmpty()) {
            continue;
        }
        const QString program = cmd.first();
        const QStringList args = cmd.mid(1);
        if (QProcess::startDetached(program, args)) {
            return;
        }
    }
    qCritical() << "Failed to open config file with any of the following commands:";
    qCritical() << "`xdg-open`, `gio open`, `flatpak spawn --host xdg-open`";
    qCritical() << "Please check if any of the commands is available in your PATH.";
    qCritical() << "You can manually open the config file at " << path;
}

void printUsage() {
    std::puts(
        "Usage: p2td [OPTION]\n"
        "\n"
        "Options:\n"
        "  --clean-x-binding-permissions  Forget the push-to-talk keys saved by the desktop's\n"
        "                                 global shortcut dialog (KDE), then exit. The next\n"
        "                                 start asks for the keys again. Quit p2td first.\n"
        "  -h, --help                     Show this help");
}

/// Handles the options that must work without a display or a tray.
/// Returns -1 to carry on with the normal start, otherwise the exit code.
int handleCommandLine(int argc, char *argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            printUsage();
            return 0;
        }
        if (std::strcmp(argv[i], "--clean-x-binding-permissions") == 0) {
            QCoreApplication core(argc, argv);
            const BindingCleanResult r =
                cleanSavedBindings(QDBusConnection::sessionBus(), QString::fromLatin1(kAppId));
            for (const QString &item : r.removed) {
                std::printf("removed: %s\n", qPrintable(item));
            }
            std::printf("%s\n", qPrintable(r.message));
            if (r.outcome == BindingCleanResult::Outcome::Cleaned) {
                std::puts("Start p2td again to pick new keys.");
            }
            return (r.outcome == BindingCleanResult::Outcome::Unsupported ||
                    r.outcome == BindingCleanResult::Outcome::Failed)
                       ? 1
                       : 0;
        }
        // Anything else (for example Qt's -platform) is left to Qt.
    }
    return -1;
}

} // namespace

int main(int argc, char *argv[]) {
    if (const int rc = handleCommandLine(argc, argv); rc >= 0) {
        return rc;
    }
    QApplication app(argc, argv);
    app.setApplicationName("p2td");
    app.setDesktopFileName(QString::fromLatin1(kAppId));

    const AppConfig config = ConfigManager::readConfig();

    PulseAudioController pulse(config.cacheInputs);
    SoundController sound;
    TrayIconManager tray;

    std::atomic<bool> pttIsDown{false};
    std::atomic<qint64> suppressPressUntilMs{0};

    auto applyMute = [&]() {
        pulse.muteAllRecordingSources();
        sound.playMute();
        tray.setIconState(false);
    };

    auto onPress = [&](int) {
        QMetaObject::invokeMethod(
            &app,
            [&]() {
                if (QDateTime::currentMSecsSinceEpoch() < suppressPressUntilMs.load()) {
                    return;
                }
                const bool wasDown = pttIsDown.exchange(true);
                if (wasDown) {
                    return;
                }
                sound.playUnmute();
                pulse.unmuteAllRecordingSources();
                tray.setIconState(true);
            },
            Qt::QueuedConnection);
    };

    auto onRelease = [&](int) {
        QMetaObject::invokeMethod(
            &app,
            [&]() {
                if (!pttIsDown.exchange(false)) {
                    return;
                }
                suppressPressUntilMs.store(QDateTime::currentMSecsSinceEpoch() + 200);
                QTimer::singleShot(config.muteDelayMs, &app, [&]() {
                    if (!pttIsDown.load()) {
                        applyMute();
                    }
                });
            },
            Qt::QueuedConnection);
    };

    sound.ensureAndLoadSounds();
    applyMute();

    if (config.showTrayIcon) {
        tray.showIcon(
            [&]() { openConfigFile(ConfigManager::configPath()); },
            [&]() { QMetaObject::invokeMethod(&app, "quit", Qt::QueuedConnection); });
    }

    if (!qEnvironmentVariable("DISPLAY").isEmpty()) {
        XInitThreads();
    }

    std::unique_ptr<PttInputBackend> input = createPttInputBackend(config, onPress, onRelease);
    if (!input) {
        qCritical() << "No PTT input backend available.";
        qCritical() << "Preferred: a desktop with the XDG GlobalShortcuts portal (GNOME 48+, KDE Plasma, ...).";
        qCritical() << "Alternatively evdev: add your user to the 'input' group and set BIND_PTT in"
                    << ConfigManager::configPath();
        qCritical() << "On X11, XRecord fallback also requires DISPLAY and the XRecord extension.";
        return 1;
    }
    qInfo() << "PTT input:" << input->backendName();

    const int exitCode = app.exec();

    input->stop();
    tray.hideIcon();
    pulse.unmuteAllRecordingSources();
    return exitCode;
}
