#pragma once

#include <QDBusConnection>
#include <QString>

struct PortalAvailability {
    bool available{false};
    unsigned version{0};
    /// Human-readable reason when not available (empty otherwise).
    QString reason;
};

/// Tell xdg-desktop-portal which application this is (org.freedesktop.host.portal.Registry).
/// Non-sandboxed apps launched from a terminal have no app ID otherwise, and portals such as
/// GlobalShortcuts need one. Must be the first portal call made on this connection, so call it
/// before detectGlobalShortcutsPortal(). Failures are logged and non-fatal.
void registerWithPortalAsHostApp(const QDBusConnection &bus);

/// Check whether org.freedesktop.portal.GlobalShortcuts is offered on this session bus.
PortalAvailability detectGlobalShortcutsPortal(const QDBusConnection &bus, int timeoutMs = 5000);
