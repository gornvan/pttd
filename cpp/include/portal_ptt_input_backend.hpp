#pragma once

#include "ptt_input_backend.hpp"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QVariantMap>

/// One entry of the portal's a(sa{sv}) shortcut lists.
struct PortalShortcut {
    QString id;
    QVariantMap props;
};
Q_DECLARE_METATYPE(PortalShortcut)
Q_DECLARE_METATYPE(QList<PortalShortcut>)

QDBusArgument &operator<<(QDBusArgument &arg, const PortalShortcut &shortcut);
const QDBusArgument &operator>>(const QDBusArgument &arg, PortalShortcut &shortcut);

/// Push-to-talk through the XDG GlobalShortcuts portal (org.freedesktop.portal.GlobalShortcuts).
///
/// Registers five equivalent push-to-talk shortcuts ("ptt", "ptt2" ... "ptt5"); the desktop lets
/// the user assign keys to any of them and leave the rest empty. Push-to-talk is active while at
/// least one assigned key is held. Keyboard shortcuts only: the portal's trigger format has no
/// pointer buttons. Works on Wayland without elevated input access. BIND_PTT is not used (the
/// desktop owns the assignment).
class PortalPttInputBackend : public QObject, public PttInputBackend {
    Q_OBJECT
public:
    PortalPttInputBackend();
    ~PortalPttInputBackend() override;

    bool loadBindingsFromConfig(const AppConfig &config, const Callback &onPress,
                                const Callback &onRelease) override;
    QString backendName() const override;
    bool start() override;
    void stop() override;

signals:
    void responseArrived();

private slots:
    void onResponse(uint code, const QVariantMap &results);
    void onActivated(const QDBusObjectPath &session, const QString &shortcutId, qulonglong timestamp,
                     const QVariantMap &options);
    void onDeactivated(const QDBusObjectPath &session, const QString &shortcutId, qulonglong timestamp,
                       const QVariantMap &options);

private:
    QString requestPath(const QString &token) const;
    // Sends a portal request method and waits for its Response signal. Returns false on a D-Bus
    // error or timeout (timedOut tells which). With keepSubscribed, a late Response is still handled.
    bool callRequest(const QString &method, const QVariantList &args, const QString &token, int timeoutMs,
                     uint &code, QVariantMap &results, bool &timedOut, bool keepSubscribed);
    void logBindResult(uint code, const QVariantMap &results) const;

    QDBusConnection bus_;
    Callback onPress_;
    Callback onRelease_;
    QStringList preferredTriggers_;
    QSet<QString> active_; // shortcut ids currently held
    QString sessionPath_;
    QString pendingBindPath_;
    bool started_{false};

    bool waiting_{false};
    bool responded_{false};
    uint responseCode_{2};
    QVariantMap responseResults_;
};
