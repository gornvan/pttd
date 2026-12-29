#pragma once

#include <QList>
#include <QString>
#include <QVariantMap>

struct AppConfig {
    QList<QString> bindPtt = {QStringLiteral("BTN_EXTRA"), QStringLiteral("KEY_CAPSLOCK")};
    bool cacheInputs = true;
    int muteDelayMs = 0;
    bool showTrayIcon = true;
    // Which input backend to use: auto (portal, then evdev, then xrecord), portal, evdev or xrecord.
    QString pttBackend = QStringLiteral("auto");
    // Preferred keys for the XDG GlobalShortcuts portal's push-to-talk slots (up to 5), e.g.
    // "CTRL+ALT+space". Empty or fewer entries = the remaining slots are left for the user to assign.
    QStringList portalTriggers;
};

class ConfigManager {
public:
    static QString configDirPath();
    static QString configPath();
    static AppConfig readConfig();

private:
    static bool parseBool(const QString &value, bool &out);
    static bool parseInt(const QString &value, int &out);
    static bool writeConfig(const AppConfig &config, const QVariantMap &extraKeys);
};
