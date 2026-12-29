#include "portal_detector.hpp"

#include "app_identity.hpp"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDebug>
#include <QVariantMap>

namespace {

constexpr const char *kPortalService = "org.freedesktop.portal.Desktop";
constexpr const char *kPortalPath = "/org/freedesktop/portal/desktop";
constexpr const char *kGlobalShortcutsInterface = "org.freedesktop.portal.GlobalShortcuts";
constexpr const char *kRegistryInterface = "org.freedesktop.host.portal.Registry";

} // namespace

void registerWithPortalAsHostApp(const QDBusConnection &bus) {
    if (!bus.isConnected()) {
        return;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(QLatin1String(kPortalService), QLatin1String(kPortalPath),
                                                      QLatin1String(kRegistryInterface), QStringLiteral("Register"));
    msg << QString::fromLatin1(kAppId) << QVariantMap();
    const QDBusMessage reply = bus.call(msg, QDBus::Block, 5000);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        // Expected when the portal is absent, too old to have the Registry, the app is sandboxed
        // (it already has an ID) or the ID was already established.
        qInfo() << "Portal host registry:" << reply.errorName() << reply.errorMessage() << "(continuing)";
        return;
    }
    qInfo() << "Registered with the desktop portal as" << kAppId;
}

PortalAvailability detectGlobalShortcutsPortal(const QDBusConnection &bus, int timeoutMs) {
    PortalAvailability result;
    if (!bus.isConnected()) {
        result.reason = QStringLiteral("no D-Bus session bus (%1)").arg(bus.lastError().message());
        return result;
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(QLatin1String(kPortalService), QLatin1String(kPortalPath),
                                                      QStringLiteral("org.freedesktop.DBus.Properties"),
                                                      QStringLiteral("Get"));
    msg << QString::fromLatin1(kGlobalShortcutsInterface) << QStringLiteral("version");
    const QDBusMessage reply = bus.call(msg, QDBus::Block, timeoutMs);

    if (reply.type() == QDBusMessage::ErrorMessage) {
        const QString name = reply.errorName();
        if (name == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown") ||
            name == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner")) {
            result.reason = QStringLiteral("xdg-desktop-portal is not running or not installed");
        } else if (name == QLatin1String("org.freedesktop.DBus.Error.UnknownInterface") ||
                   name == QLatin1String("org.freedesktop.DBus.Error.UnknownProperty") ||
                   name == QLatin1String("org.freedesktop.DBus.Error.UnknownObject") ||
                   name == QLatin1String("org.freedesktop.DBus.Error.InvalidArgs")) {
            result.reason = QStringLiteral("this desktop's portal does not offer GlobalShortcuts");
        } else if (name == QLatin1String("org.freedesktop.DBus.Error.NoReply") ||
                   name == QLatin1String("org.freedesktop.DBus.Error.Timeout")) {
            result.reason = QStringLiteral("the portal did not answer within %1 ms").arg(timeoutMs);
        } else {
            result.reason = QStringLiteral("%1: %2").arg(name, reply.errorMessage());
        }
        return result;
    }

    const QVariant first = reply.arguments().value(0);
    const QVariant inner = first.value<QDBusVariant>().variant();
    bool ok = false;
    const unsigned version = inner.toUInt(&ok);
    if (!ok) {
        result.reason = QStringLiteral("unexpected reply to the GlobalShortcuts version query");
        return result;
    }
    result.available = true;
    result.version = version;
    return result;
}
