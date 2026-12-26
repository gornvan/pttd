#include "portal_ptt_input_backend.hpp"

#include "config_manager.hpp"

#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDebug>
#include <QEventLoop>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>

namespace {

constexpr const char *kService = "org.freedesktop.portal.Desktop";
constexpr const char *kPath = "/org/freedesktop/portal/desktop";
constexpr const char *kShortcutsInterface = "org.freedesktop.portal.GlobalShortcuts";
constexpr const char *kRequestInterface = "org.freedesktop.portal.Request";
constexpr const char *kSessionInterface = "org.freedesktop.portal.Session";
constexpr const char *kShortcutId = "ptt";

// How long to wait for CreateSession, and for BindShortcuts to answer before assuming the desktop
// is showing its shortcut dialog and waiting for the user.
constexpr int kCreateSessionTimeoutMs = 10000;
constexpr int kBindQuickTimeoutMs = 8000;

QString randomToken(const QString &prefix) {
    return prefix + QString::number(QRandomGenerator::global()->generate(), 16);
}

QString objectPathOf(const QVariant &value) {
    if (value.metaType() == QMetaType::fromType<QDBusObjectPath>()) {
        return value.value<QDBusObjectPath>().path();
    }
    return value.toString();
}

} // namespace

QDBusArgument &operator<<(QDBusArgument &arg, const PortalShortcut &shortcut) {
    arg.beginStructure();
    arg << shortcut.id << shortcut.props;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, PortalShortcut &shortcut) {
    arg.beginStructure();
    arg >> shortcut.id >> shortcut.props;
    arg.endStructure();
    return arg;
}

PortalPttInputBackend::PortalPttInputBackend() : bus_(QDBusConnection::sessionBus()) {
    qDBusRegisterMetaType<PortalShortcut>();
    qDBusRegisterMetaType<QList<PortalShortcut>>();
}

PortalPttInputBackend::~PortalPttInputBackend() {
    stop();
}

QString PortalPttInputBackend::backendName() const {
    return QStringLiteral("xdg-portal");
}

bool PortalPttInputBackend::loadBindingsFromConfig(const AppConfig &config, const Callback &onPress,
                                                   const Callback &onRelease) {
    onPress_ = onPress;
    onRelease_ = onRelease;

    preferredTrigger_.clear();
    const QString trigger = config.portalTrigger.trimmed();
    if (!trigger.isEmpty()) {
        // XDG shortcuts spec: modifiers and an XKB key name joined with '+', e.g. CTRL+ALT+space.
        static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_]+(\\+[A-Za-z0-9_]+)*$"));
        if (valid.match(trigger).hasMatch()) {
            preferredTrigger_ = trigger;
        } else {
            qWarning() << "Ignoring invalid PORTAL_TRIGGER (expected e.g. CTRL+ALT+space):" << trigger;
        }
    }
    return true;
}

QString PortalPttInputBackend::requestPath(const QString &token) const {
    QString sender = bus_.baseService();
    sender.remove(0, 1); // leading ':'
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    return QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
}

bool PortalPttInputBackend::callRequest(const QString &method, const QVariantList &args, const QString &token,
                                        int timeoutMs, uint &code, QVariantMap &results, bool &timedOut,
                                        bool keepSubscribed) {
    timedOut = false;
    const QString path = requestPath(token);

    // Subscribe before calling: the Response may arrive immediately after the call returns.
    responded_ = false;
    waiting_ = true;
    bus_.connect(QLatin1String(kService), path, QLatin1String(kRequestInterface), QStringLiteral("Response"), this,
                 SLOT(onResponse(uint, QVariantMap)));

    QDBusMessage msg = QDBusMessage::createMethodCall(QLatin1String(kService), QLatin1String(kPath),
                                                      QLatin1String(kShortcutsInterface), method);
    msg.setArguments(args);
    const QDBusMessage reply = bus_.call(msg, QDBus::Block, 5000);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qWarning() << "Portal" << method << "failed:" << reply.errorName() << reply.errorMessage();
        waiting_ = false;
        bus_.disconnect(QLatin1String(kService), path, QLatin1String(kRequestInterface),
                        QStringLiteral("Response"), this, SLOT(onResponse(uint, QVariantMap)));
        return false;
    }

    if (!responded_) {
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        connect(this, &PortalPttInputBackend::responseArrived, &loop, &QEventLoop::quit);
        connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        timer.start(timeoutMs);
        loop.exec();
    }
    waiting_ = false;

    if (!responded_) {
        timedOut = true;
        if (keepSubscribed) {
            pendingBindPath_ = path;
        } else {
            bus_.disconnect(QLatin1String(kService), path, QLatin1String(kRequestInterface),
                            QStringLiteral("Response"), this, SLOT(onResponse(uint, QVariantMap)));
        }
        return false;
    }
    code = responseCode_;
    results = responseResults_;
    return true;
}

bool PortalPttInputBackend::start() {
    if (started_) {
        return true;
    }
    if (!bus_.isConnected()) {
        qWarning() << "Portal PTT: no D-Bus session bus";
        return false;
    }

    // 1. CreateSession
    const QString createToken = randomToken(QStringLiteral("p2td_req_"));
    const QString sessionToken = randomToken(QStringLiteral("p2td_ses_"));
    QVariantMap createOptions;
    createOptions.insert(QStringLiteral("handle_token"), createToken);
    createOptions.insert(QStringLiteral("session_handle_token"), sessionToken);

    uint code = 2;
    QVariantMap results;
    bool timedOut = false;
    if (!callRequest(QStringLiteral("CreateSession"), {createOptions}, createToken, kCreateSessionTimeoutMs, code,
                     results, timedOut, false)) {
        qWarning() << "Portal PTT: CreateSession" << (timedOut ? "timed out" : "failed");
        return false;
    }
    if (code != 0) {
        qWarning() << "Portal PTT: CreateSession was refused (response code" << code << ")";
        return false;
    }
    sessionPath_ = objectPathOf(results.value(QStringLiteral("session_handle")));
    if (sessionPath_.isEmpty()) {
        qWarning() << "Portal PTT: CreateSession returned no session handle";
        return false;
    }

    // 2. Listen for activations before binding, so none is missed.
    bus_.connect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kShortcutsInterface),
                 QStringLiteral("Activated"), this,
                 SLOT(onActivated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
    bus_.connect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kShortcutsInterface),
                 QStringLiteral("Deactivated"), this,
                 SLOT(onDeactivated(QDBusObjectPath, QString, qulonglong, QVariantMap)));

    // 3. BindShortcuts: one shortcut, the desktop lets the user pick the keys.
    PortalShortcut shortcut;
    shortcut.id = QString::fromLatin1(kShortcutId);
    shortcut.props.insert(QStringLiteral("description"),
                          QStringLiteral("Push to talk (unmute the microphone while held)"));
    if (!preferredTrigger_.isEmpty()) {
        shortcut.props.insert(QStringLiteral("preferred_trigger"), preferredTrigger_);
    }
    const QList<PortalShortcut> shortcuts{shortcut};

    const QString bindToken = randomToken(QStringLiteral("p2td_bind_"));
    QVariantMap bindOptions;
    bindOptions.insert(QStringLiteral("handle_token"), bindToken);

    const QVariantList bindArgs{QVariant::fromValue(QDBusObjectPath(sessionPath_)), QVariant::fromValue(shortcuts),
                                QString(), bindOptions};
    if (!callRequest(QStringLiteral("BindShortcuts"), bindArgs, bindToken, kBindQuickTimeoutMs, code, results,
                     timedOut, true)) {
        if (timedOut) {
            qInfo() << "Portal PTT: waiting for you to confirm the shortcut in the desktop's dialog...";
            started_ = true;
            return true;
        }
        stop();
        return false;
    }
    if (code != 0) {
        qWarning() << "Portal PTT: BindShortcuts did not succeed (response code" << code
                   << "; 1 = cancelled by the user, 2 = other error)";
        stop();
        return false;
    }
    logBindResult(code, results);
    started_ = true;
    return true;
}

void PortalPttInputBackend::logBindResult(uint code, const QVariantMap &results) const {
    if (code != 0) {
        qWarning() << "Portal PTT: the shortcut was not bound (response code" << code
                   << "). Push-to-talk will not work; set PTT_BACKEND: evdev or xrecord to bypass the portal.";
        return;
    }
    const QList<PortalShortcut> bound = qdbus_cast<QList<PortalShortcut>>(results.value(QStringLiteral("shortcuts")));
    for (const PortalShortcut &s : bound) {
        qInfo() << "Portal PTT: shortcut" << s.id << "bound, trigger:"
                << s.props.value(QStringLiteral("trigger_description")).toString();
    }
    if (bound.isEmpty()) {
        qInfo() << "Portal PTT: shortcut bound";
    }
}

void PortalPttInputBackend::onResponse(uint code, const QVariantMap &results) {
    responseCode_ = code;
    responseResults_ = results;
    responded_ = true;
    if (waiting_) {
        emit responseArrived();
        return;
    }
    // A Response nobody was waiting for: the user finished the desktop's shortcut dialog late.
    logBindResult(code, results);
}

void PortalPttInputBackend::onActivated(const QDBusObjectPath &session, const QString &shortcutId, qulonglong,
                                        const QVariantMap &) {
    if (session.path() != sessionPath_ || shortcutId != QLatin1String(kShortcutId)) {
        return;
    }
    qInfo() << "Portal PTT: pressed";
    if (onPress_) {
        onPress_(0);
    }
}

void PortalPttInputBackend::onDeactivated(const QDBusObjectPath &session, const QString &shortcutId, qulonglong,
                                          const QVariantMap &) {
    if (session.path() != sessionPath_ || shortcutId != QLatin1String(kShortcutId)) {
        return;
    }
    qInfo() << "Portal PTT: released";
    if (onRelease_) {
        onRelease_(0);
    }
}

void PortalPttInputBackend::stop() {
    if (!sessionPath_.isEmpty() && bus_.isConnected()) {
        bus_.disconnect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kShortcutsInterface),
                        QStringLiteral("Activated"), this,
                        SLOT(onActivated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
        bus_.disconnect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kShortcutsInterface),
                        QStringLiteral("Deactivated"), this,
                        SLOT(onDeactivated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
        QDBusMessage close = QDBusMessage::createMethodCall(QLatin1String(kService), sessionPath_,
                                                            QLatin1String(kSessionInterface), QStringLiteral("Close"));
        bus_.call(close, QDBus::Block, 2000);
    }
    sessionPath_.clear();
    started_ = false;
}
