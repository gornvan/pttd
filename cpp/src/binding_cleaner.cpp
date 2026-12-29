#include "binding_cleaner.hpp"

#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QSet>

namespace {

const QString kService = QStringLiteral("org.kde.kglobalaccel");
const QString kPath = QStringLiteral("/kglobalaccel");
const QString kInterface = QStringLiteral("org.kde.KGlobalAccel");
const QString kComponentInterface = QStringLiteral("org.kde.kglobalaccel.Component");
const QString kNoSuchComponent = QStringLiteral("org.kde.kglobalaccel.NoSuchComponent");

// Ids the portal backend has ever registered (see portal_ptt_input_backend.cpp).
const QStringList kKnownActionIds = {"ptt", "ptt2", "ptt3", "ptt4", "ptt5"};

QDBusMessage call(const QDBusConnection &bus, const QString &path, const QString &iface,
                  const QString &method, const QVariantList &args = {}) {
    QDBusMessage msg = QDBusMessage::createMethodCall(kService, path, iface, method);
    msg.setArguments(args);
    return bus.call(msg, QDBus::Block, 5000);
}

/// Components that belong to the app. Since Plasma 6.3 the component is named
/// exactly like the app id; older Plasma added a per-session suffix, which left
/// stale duplicates behind, so everything that starts with the id is taken.
QStringList findComponents(const QDBusConnection &bus, const QString &appId, QString *error) {
    QStringList found;

    const QDBusMessage all = call(bus, kPath, kInterface, "allComponents");
    if (all.type() == QDBusMessage::ReplyMessage && !all.arguments().isEmpty()) {
        const auto paths = qdbus_cast<QList<QDBusObjectPath>>(all.arguments().first());
        for (const QDBusObjectPath &p : paths) {
            const QDBusMessage name = call(bus, p.path(), "org.freedesktop.DBus.Properties", "Get",
                                           {kComponentInterface, "uniqueName"});
            if (name.type() != QDBusMessage::ReplyMessage || name.arguments().isEmpty()) {
                continue;
            }
            const QString unique = name.arguments().first().value<QDBusVariant>().variant().toString();
            if (unique == appId || unique.startsWith(appId + "_") || unique.startsWith(appId + ".")) {
                found << unique;
            }
        }
        return found;
    }

    // allComponents unavailable: ask for the exact name instead.
    const QDBusMessage one = call(bus, kPath, kInterface, "getComponent", {appId});
    if (one.type() == QDBusMessage::ReplyMessage) {
        found << appId;
    } else if (one.errorName() != kNoSuchComponent) {
        *error = one.errorName() + ": " + one.errorMessage();
    }
    return found;
}

QString componentPath(const QString &unique) {
    QString mangled = unique;
    for (QChar &c : mangled) {
        if (!c.isLetterOrNumber() || c.unicode() > 127) {
            c = QLatin1Char('_');
        }
    }
    return QStringLiteral("/component/") + mangled;
}

} // namespace

BindingCleanResult cleanSavedBindings(const QDBusConnection &bus, const QString &appId) {
    BindingCleanResult result;

    if (!bus.isConnected()) {
        result.outcome = BindingCleanResult::Outcome::Failed;
        result.message = "Cannot connect to the D-Bus session bus.";
        return result;
    }

    QDBusConnectionInterface *iface = bus.interface();
    const bool running = iface && iface->isServiceRegistered(kService);
    const bool activatable = iface && iface->activatableServiceNames().value().contains(kService);
    if (!running && !activatable) {
        result.outcome = BindingCleanResult::Outcome::Unsupported;
        result.message =
            "This desktop has no KDE global shortcut service (org.kde.kglobalaccel). "
            "Remove the p2td shortcut in your desktop's own keyboard-shortcut settings instead.";
        return result;
    }

    QString error;
    const QStringList components = findComponents(bus, appId, &error);
    if (!error.isEmpty()) {
        result.outcome = BindingCleanResult::Outcome::Failed;
        result.message = "KDE global shortcut service error: " + error;
        return result;
    }
    if (components.isEmpty()) {
        result.outcome = BindingCleanResult::Outcome::NothingToClean;
        result.message = "KDE has no saved shortcuts for " + appId + ".";
        return result;
    }

    for (const QString &component : components) {
        QSet<QString> actions(kKnownActionIds.begin(), kKnownActionIds.end());
        const QDBusMessage names = call(bus, componentPath(component), kComponentInterface, "shortcutNames");
        if (names.type() == QDBusMessage::ReplyMessage && !names.arguments().isEmpty()) {
            for (const QString &n : names.arguments().first().toStringList()) {
                actions.insert(n);
            }
        }
        QStringList ordered = QStringList(actions.begin(), actions.end());
        ordered.sort();
        for (const QString &action : ordered) {
            const QDBusMessage r = call(bus, kPath, kInterface, "unregister", {component, action});
            if (r.type() == QDBusMessage::ReplyMessage) {
                const bool wasBool = !r.arguments().isEmpty() && r.arguments().first().typeId() == QMetaType::Bool;
                // unregister() reports whether the action existed; only those count.
                if (!wasBool || r.arguments().first().toBool()) {
                    result.removed << component + "/" + action;
                }
            }
        }
    }

    if (result.removed.isEmpty()) {
        result.outcome = BindingCleanResult::Outcome::NothingToClean;
        result.message = "KDE has no saved shortcuts for " + appId + ".";
    } else {
        result.outcome = BindingCleanResult::Outcome::Cleaned;
        result.message = "Removed " + QString::number(result.removed.size()) + " saved shortcut(s).";
    }
    return result;
}
