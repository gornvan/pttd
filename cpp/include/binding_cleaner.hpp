#pragma once

#include <QDBusConnection>
#include <QString>
#include <QStringList>

/// Outcome of removing p2td's saved global-shortcut assignments.
struct BindingCleanResult {
    enum class Outcome {
        Cleaned,        ///< at least one saved shortcut was removed
        NothingToClean, ///< KDE has no saved shortcuts for p2td
        Unsupported,    ///< no KDE global shortcut service on the bus
        Failed,         ///< the service answered with an unexpected error
    };
    Outcome outcome = Outcome::Failed;
    QStringList removed;  ///< "<component>/<action>" entries that were unregistered
    QString message;      ///< human readable explanation
};

/// Removes the shortcuts the desktop saved for `appId` (the portal assignments
/// the user made in the shortcut dialog).
///
/// The XDG GlobalShortcuts portal has no "unbind" call and never tells the
/// application which keys the user picked, so there is nothing p2td could undo
/// through the portal. On KDE the assignments live in KGlobalAccel, which has
/// a D-Bus interface for exactly this; that is what is used here. Other
/// desktops report `Unsupported`.
BindingCleanResult cleanSavedBindings(const QDBusConnection &bus, const QString &appId);
