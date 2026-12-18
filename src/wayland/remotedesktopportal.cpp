// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "remotedesktopportal.h"
#include "remotedesktopsession.h"
#include "screencastportal.h"
#include "dbushelpers.h"
#include "loggings.h"
#include "amhelper.h"
#include "treelandintegration.h"
#include "restoredata.h"
#include "protocols/virtualinput.h"
#include "protocols/common.h"
#include "remotedesktopchooser.h"
#include "request2.h"
#include "utils.h"
#include "screenlistmodel.h"

#include <QScopeGuard>
#include <QDBusError>
#include <algorithm>

RemoteDesktopPortal::RemoteDesktopPortal(PortalWaylandContext *context)
    : AbstractWaylandPortal(context)
    , m_tray(new QSystemTrayIcon(QIcon::fromTheme(QStringLiteral("portal-screencast")), this))
{
    m_tray->setContextMenu(&m_menu);
}

RemoteDesktopPortal::~RemoteDesktopPortal()
{
}

uint RemoteDesktopPortal::AvailableDeviceTypes() const
{
    const auto display = waylandDisplay();
    if (!display)
        return PortalCommon::None;

    uint types = PortalCommon::None;
    if (display->hasRegistryGlobal(u"zwp_virtual_keyboard_manager_v1"))
        types |= PortalCommon::Keyboard;
    if (display->hasRegistryGlobal(u"zwlr_virtual_pointer_manager_v1"))
        types |= PortalCommon::Pointer;

    // TODO(zzxyb): PortalCommon::TouchScreen
    return types;
}

uint RemoteDesktopPortal::CreateSession(const QDBusObjectPath &handle,
                                        const QDBusObjectPath &session_handle,
                                        const QString &app_id,
                                        const QVariantMap &options,
                                        QVariantMap &results)
{
    Q_UNUSED(results);
    qCDebug(REMOTEDESKTOP) << "CreateSession called with parameters:";
    qCDebug(REMOTEDESKTOP) << "    handle: " << handle.path();
    qCDebug(REMOTEDESKTOP) << "    session_handle: " << session_handle.path();
    qCDebug(REMOTEDESKTOP) << "    app_id: " << app_id;
    qCDebug(REMOTEDESKTOP) << "    options: " << options;

    if (!globalIntergration->isOutputStreamingAvailable()) {
        qCWarning(REMOTEDESKTOP) << "screencopy does not seem to be available";
        return PortalResponse::OtherError;
    }

    auto *session = qobject_cast<RemoteDesktopSession *>(
        Session::createSession(this, Session::RemoteDesktop, app_id, session_handle.path()));
    if (!session)
        return PortalResponse::OtherError;

    m_tray->setToolTip(tr("RemoteDesktop access for [%1]").arg(AMHelpers::nameFromAM(app_id)));
    QAction *action = new QAction(tr("Stop [%1] RemoteDesktop").arg(AMHelpers::nameFromAM(app_id)), &m_menu);
    connect(action, &QAction::triggered, this, [this]{
        QAction *action = static_cast<QAction *>(sender());
        ScreenCastSession *session = m_sessionActions.key(action);
        if (session) {
            session->close();
        } else {
            qCCritical(SCREENCAST) << "Triggered action not found in m_sessionActions; cannot close session.";
        }
    });
    m_menu.addAction(action);
    m_sessionActions.insert(qobject_cast<RemoteDesktopSession *>(session), action);
    m_tray->show();

    connect(session, &Session::closed, [session, this] {
        auto remoteSession = qobject_cast<RemoteDesktopSession *>(session);
        QAction *action = m_sessionActions.value(remoteSession);
        m_menu.removeAction(action);
        m_sessionActions.remove(remoteSession);
        delete action;
        if (m_menu.actions().isEmpty()) {
            m_tray->hide();
        }

        const auto streams = remoteSession->streams();
        for (const Stream &stream : streams) {
            globalIntergration->stopStreaming(stream.nodeId);
        }
    });

    return PortalResponse::Success;
}

uint RemoteDesktopPortal::SelectDevices(const QDBusObjectPath &handle,
                                        const QDBusObjectPath &session_handle,
                                        const QString &app_id,
                                        const QVariantMap &options,
                                        QVariantMap &results)
{
    Q_UNUSED(results);
    qCDebug(REMOTEDESKTOP) << "SelectDevices called with parameters:";
    qCDebug(REMOTEDESKTOP) << "    handle: " << handle.path();
    qCDebug(REMOTEDESKTOP) << "    session_handle: " << session_handle.path();
    qCDebug(REMOTEDESKTOP) << "    app_id: " << app_id;
    qCDebug(REMOTEDESKTOP) << "    options: " << options;

    const auto supportedTypes = static_cast<PortalCommon::DeviceTypes>(AvailableDeviceTypes());
    const auto requestedTypes = static_cast<PortalCommon::DeviceTypes>(
        options.value(QStringLiteral("types"), static_cast<uint>(supportedTypes)).toUInt());
    const auto types = requestedTypes & supportedTypes;
    if (requestedTypes != PortalCommon::None && types == PortalCommon::None) {
        qCWarning(REMOTEDESKTOP) << "No supported remote desktop device types were requested:" << requestedTypes;
        return PortalResponse::OtherError;
    }

    RemoteDesktopSession *session = Session::getSession<RemoteDesktopSession>(session_handle.path());
    if (!session) {
        qCWarning(REMOTEDESKTOP) << "Tried to select sources on non-existing session " << session_handle.path();
        return PortalResponse::OtherError;
    }

    session->setDeviceTypes(types);
    session->setPersistMode(PortalCommon::PersistMode(options.value(QStringLiteral("persist_mode")).toUInt()));
    session->setRestoreData(options.value(QStringLiteral("restore_data")));

    return PortalResponse::Success;
}

static std::pair<PortalResponse::Response, QVariantMap>
continueStart(RemoteDesktopSession *session,
              const QList<QPointer<QScreen>> &selectedOutputs,
              bool allowRestore)
{
    QVariantMap results;
    QPointer<RemoteDesktopSession> guardedSession(session);
    Streams streams;
    QVariantList outputNames;
    for (const auto &screen : selectedOutputs)
        if (screen)
            outputNames.append(screen->name());
    auto rollback = qScopeGuard([&streams] {
        for (const auto &stream : streams)
            globalIntergration->stopStreaming(stream.nodeId);
    });

    if (session->screenSharingEnabled()) {
        for (const auto &screen : selectedOutputs) {
            if (!screen || !qGuiApp->screens().contains(screen)) {
                qCWarning(REMOTEDESKTOP) << "Selected screen disappeared";
                return {PortalResponse::OtherError, {}};
            }
            Stream stream = globalIntergration->startStreamingOutput(screen, session->cursorMode());
            if (!stream.isValid())
                return {PortalResponse::OtherError, {}};
            // Advertise the same coordinate space used by absolute pointer events.
            const QSize captureSize = stream.stream->captureSize();
            if (!captureSize.isEmpty())
                stream.map.insert(QStringLiteral("size"), captureSize);
            streams.push_back(stream);
            if (!guardedSession)
                return {PortalResponse::OtherError, {}};
        }

        if (!guardedSession || streams.isEmpty()) {
            return {PortalResponse::OtherError, {}};
        }

        results.insert(QStringLiteral("streams"), QVariant::fromValue<Streams>(streams));
    } else {
        qCWarning(REMOTEDESKTOP()) << "Only stream input";
        session->refreshDescription();
    }
    session->acquireStreamingInput();
    if (!session->inputAcquired())
        return {PortalResponse::OtherError, {}};
    for (const auto &stream : streams)
        if (!stream.isValid())
            return {PortalResponse::OtherError, {}};
    if (!streams.isEmpty()) {
        session->setStreams(streams);
    }
    rollback.dismiss();
    results.insert(QStringLiteral("devices"), QVariant::fromValue<uint>(session->deviceTypes()));
    results.insert(QStringLiteral("clipboard_enabled"), session->clipboardEnabled());
    if (!allowRestore)
        session->setPersistMode(PortalCommon::NoPersist);
    results.insert(QStringLiteral("persist_mode"), quint32(session->persistMode()));
    if (session->persistMode() != PortalCommon::NoPersist) {
        const RestoreData restoreData = {QStringLiteral("DDE"),
                                          RestoreData::currentRestoreDataVersion(),
                                          QVariantMap{{QStringLiteral("screenShareEnabled"), session->screenSharingEnabled()},
                                                       {QStringLiteral("devices"), static_cast<quint32>(session->deviceTypes())},
                                                       {QStringLiteral("clipboardEnabled"), session->clipboardEnabled()},
                                                       {QStringLiteral("outputs"), outputNames}}};
        results.insert(QStringLiteral("restore_data"), QVariant::fromValue<RestoreData>(restoreData));
    }
    return {PortalResponse::Success, results};
}

void RemoteDesktopPortal::Start(const QDBusObjectPath &handle,
                                const QDBusObjectPath &session_handle,
                                const QString &app_id,
                                const QString &parent_window,
                                const QVariantMap &options,
                                const QDBusMessage &message,
                                uint &replyResponse,
                                QVariantMap &replyResults)
{
    qCDebug(REMOTEDESKTOP) << "Start called with parameters:";
    qCDebug(REMOTEDESKTOP) << "    handle: " << handle.path();
    qCDebug(REMOTEDESKTOP) << "    session_handle: " << session_handle.path();
    qCDebug(REMOTEDESKTOP) << "    app_id: " << app_id;
    qCDebug(REMOTEDESKTOP) << "    parent_window: " << parent_window;
    qCDebug(REMOTEDESKTOP) << "    options: " << options;

    RemoteDesktopSession *session = Session::getSession<RemoteDesktopSession>(session_handle.path());
    if (!session) {
        qCWarning(REMOTEDESKTOP) << "Tried to call start on non-existing session " << session_handle.path();
        replyResponse = PortalResponse::OtherError;
        return;
    }

    if (QGuiApplication::screens().isEmpty()) {
        qCWarning(REMOTEDESKTOP) << "Failed to show dialog as there is no screen to select";
        replyResponse = PortalResponse::OtherError;
        return;
    }

    bool restored = false;
    QList<QPointer<QScreen>> selectedOutputs;
    if (session->restoreData().isValid()) {
        const RestoreData restoreData = qdbus_cast<RestoreData>(session->restoreData().value<QDBusArgument>());
        if (restoreData.session == QLatin1String("DDE") && restoreData.version == RestoreData::currentRestoreDataVersion()) {
            const PortalCommon::DeviceTypes devices = static_cast<PortalCommon::DeviceTypes>(restoreData.payload["devices"].toUInt());
            if (session->deviceTypes() != devices) {
                qCDebug(REMOTEDESKTOP) << "Not restoring session as requested devices don't match";
            } else if (session->screenSharingEnabled() != restoreData.payload["screenShareEnabled"].toBool()) {
                qCDebug(REMOTEDESKTOP) << "Not restoring session as requested screen sharing doesn't match";
            } else if (session->clipboardEnabled() != restoreData.payload["clipboardEnabled"].toBool()) {
                qCDebug(REMOTEDESKTOP) << "Not restoring session as clipboard enabled doesn't match";
            } else {
                restored = true;
                ScreenListModel screenModel(this);
                const QVariantList outputNames = restoreData.payload.value(QStringLiteral("outputs")).toList();
                for (const QVariant &outputName : outputNames) {
                    for (int i = 0; i < screenModel.rowCount(); ++i) {
                        QScreen *screen = screenModel.outputAt(i);
                        if (screen && screen->name() == outputName.toString())
                            selectedOutputs.append(screen);
                    }
                }
            }
        }
    }

    message.setDelayedReply(true);

    QFuture<QVariantList> results;
    if (restored) {
        std::tie(replyResponse, replyResults) = continueStart(session, selectedOutputs, true);
        return;
    } else {
        auto *dialog = new RemoteDesktopChooser(app_id,
                                                session->deviceTypes(),
                                                session->screenSharingEnabled(),
                                                this);
        if (!dialog->windowHandle()) {
            dialog->deleteLater();
            replyResponse = PortalResponse::OtherError;
            return;
        }
        Utils::setParentWindow(dialog->windowHandle(), parent_window);
        dialog->showWindow();
        Request2::makeClosableDialogRequestWithSession(handle, dialog, session);
        delayReply(message, dialog, this,
                   [session = QPointer<RemoteDesktopSession>(session), dialog](RemoteDesktopChooser::DialogResult result) -> QVariantList {
            if (result == RemoteDesktopChooser::Rejected) {
                return {PortalResponse::Cancelled, QVariantMap{}};
            }
            session->setDeviceTypes(dialog->selectedDevices());
            auto [response, results] = continueStart(session,
                                                     dialog->selectedOutputs(),
                                                     dialog->allowRestore());
            return {response, results};
        });
    }
}

namespace {
RemoteDesktopSession *inputSession(const QDBusObjectPath &handle, PortalCommon::DeviceType device, const char *event)
{
    auto *session = Session::getSession<RemoteDesktopSession>(handle.path());
    if (!session) {
        qCWarning(REMOTEDESKTOP) << event << "received for an unknown session" << handle.path();
        return nullptr;
    }
    if (!session->inputAcquired() || !session->deviceTypes().testFlag(device) || !session->virtualInput()) {
        qCWarning(REMOTEDESKTOP) << event << "rejected for session" << handle.path()
                               << "inputAcquired=" << session->inputAcquired()
                               << "grantedDevices=" << session->deviceTypes();
        return nullptr;
    }
    const bool available = device == PortalCommon::Pointer
        ? session->virtualInput()->pointerAvailable()
        : session->virtualInput()->keyboardAvailable();
    if (!available) {
        qCWarning(REMOTEDESKTOP) << event << "rejected because the desktop seat or virtual device is unavailable"
                               << handle.path();
        return nullptr;
    }
    qCDebug(REMOTEDESKTOP) << "Forwarding" << event << "for session" << handle.path();
    return session;
}
}

void RemoteDesktopPortal::NotifyPointerMotion(const QDBusObjectPath &session_handle, const QVariantMap &options, double dx, double dy)
{
    qCDebug(REMOTEDESKTOP) << "NotifyPointerMotion called with parameters:";
    qCDebug(REMOTEDESKTOP) << "    session_handle: " << session_handle.path();
    qCDebug(REMOTEDESKTOP) << "    options: " << options;
    qCDebug(REMOTEDESKTOP) << "    dx: " << dx;
    qCDebug(REMOTEDESKTOP) << "    dy: " << dy;

    RemoteDesktopSession *session = inputSession(session_handle, PortalCommon::Pointer, "NotifyPointerMotion");

    if (!session)
        return;

    session->virtualInput()->pointerMotion(dx, dy);
}

void RemoteDesktopPortal::NotifyPointerMotionAbsolute(const QDBusObjectPath &session_handle, const QVariantMap &options, uint stream, double x, double y)
{
    qCDebug(REMOTEDESKTOP) << "NotifyPointerMotionAbsolute called with parameters:";
    qCDebug(REMOTEDESKTOP) << "    session_handle: " << session_handle.path();
    qCDebug(REMOTEDESKTOP) << "    options: " << options;
    qCDebug(REMOTEDESKTOP) << "    stream: " << stream;
    qCDebug(REMOTEDESKTOP) << "    x: " << x;
    qCDebug(REMOTEDESKTOP) << "    y: " << y;

    RemoteDesktopSession *session = inputSession(session_handle, PortalCommon::Pointer, "NotifyPointerMotionAbsolute");

    if (!session)
        return;

    const Streams streams = session->streams();
    const auto it = std::find_if(streams.cbegin(), streams.cend(), [stream](const Stream &candidate) { return candidate.nodeId == stream; });
    if (it == streams.cend()) {
        qCWarning(REMOTEDESKTOP) << "Unknown PipeWire stream" << stream;
        return;
    }
    if (!it->output || !it->isValid()) {
        qCWarning(REMOTEDESKTOP) << "Cannot map absolute pointer motion to an active output for stream" << stream;
        return;
    }
    const QSize size = it->map.value(QStringLiteral("size")).toSize();
    if (size.isEmpty())
        return;

    session->virtualInput()->pointerMotionAbsolute(x, y, size.width(), size.height(), it->output);
}

void RemoteDesktopPortal::NotifyPointerButton(const QDBusObjectPath &session_handle, const QVariantMap &options, int button, uint state)
{
    qCDebug(REMOTEDESKTOP) << "NotifyPointerButton called with parameters:";
    qCDebug(REMOTEDESKTOP) << "    session_handle: " << session_handle.path();
    qCDebug(REMOTEDESKTOP) << "    options: " << options;
    qCDebug(REMOTEDESKTOP) << "    button: " << button;
    qCDebug(REMOTEDESKTOP) << "    state: " << state;

    RemoteDesktopSession *session = inputSession(session_handle, PortalCommon::Pointer, "NotifyPointerButton");

    if (!session)
        return;

    if (button < 0)
        return;

    session->virtualInput()->pointerButton(static_cast<uint32_t>(button), state != 0);
}

void RemoteDesktopPortal::NotifyPointerAxis(const QDBusObjectPath &session_handle, const QVariantMap &options, double dx, double dy)
{
    qCDebug(REMOTEDESKTOP) << "NotifyPointerAxis called with parameters:";
    qCDebug(REMOTEDESKTOP) << "    session_handle: " << session_handle.path();
    qCDebug(REMOTEDESKTOP) << "    options: " << options;
    qCDebug(REMOTEDESKTOP) << "    dx: " << dx;
    qCDebug(REMOTEDESKTOP) << "    dy: " << dy;

    RemoteDesktopSession *session = inputSession(session_handle, PortalCommon::Pointer, "NotifyPointerAxis");

    if (!session)
        return;

    session->virtualInput()->pointerAxis(dx, dy, options.value(QStringLiteral("finish")).toBool());
}

void RemoteDesktopPortal::NotifyPointerAxisDiscrete(const QDBusObjectPath &session_handle, const QVariantMap &options, uint axis, int steps)
{
    qCDebug(REMOTEDESKTOP) << "NotifyPointerAxisDiscrete called with parameters:";
    qCDebug(REMOTEDESKTOP) << "    session_handle: " << session_handle.path();
    qCDebug(REMOTEDESKTOP) << "    options: " << options;
    qCDebug(REMOTEDESKTOP) << "    axis: " << axis;
    qCDebug(REMOTEDESKTOP) << "    steps: " << steps;

    RemoteDesktopSession *session = inputSession(session_handle, PortalCommon::Pointer, "NotifyPointerAxisDiscrete");

    if (!session)
        return;

    session->virtualInput()->pointerAxisDiscrete(axis, steps);
}

void RemoteDesktopPortal::NotifyKeyboardKeysym(const QDBusObjectPath &session_handle, const QVariantMap &options, int keysym, uint state)
{
    Q_UNUSED(options)

    RemoteDesktopSession *session = inputSession(session_handle, PortalCommon::Keyboard, "NotifyKeyboardKeysym");

    if (!session)
        return;

    if (keysym < 0)
        return;

    if (!session->virtualInput()->keyboardKeysym(static_cast<uint32_t>(keysym), state != 0))
        qCWarning(REMOTEDESKTOP) << "Keysym is not present in the virtual keyboard keymap:" << keysym;
}

void RemoteDesktopPortal::NotifyKeyboardKeycode(const QDBusObjectPath &session_handle, const QVariantMap &options, int keycode, uint state)
{
    qCDebug(REMOTEDESKTOP) << "NotifyKeyboardKeycode called with parameters:";
    qCDebug(REMOTEDESKTOP) << "    session_handle: " << session_handle.path();
    qCDebug(REMOTEDESKTOP) << "    options: " << options;
    qCDebug(REMOTEDESKTOP) << "    keycode: " << keycode;
    qCDebug(REMOTEDESKTOP) << "    state: " << state;

    RemoteDesktopSession *session = inputSession(session_handle, PortalCommon::Keyboard, "NotifyKeyboardKeycode");

    if (!session)
        return;

    if (keycode < 0)
        return;

    session->virtualInput()->keyboardKeycode(static_cast<uint32_t>(keycode), state != 0);
}

void RemoteDesktopPortal::NotifyTouchDown(const QDBusObjectPath &session_handle, const QVariantMap &options, uint stream, uint slot, double x, double y)
{
    Q_UNUSED(options)
    Q_UNUSED(stream)

    RemoteDesktopSession *session = Session::getSession<RemoteDesktopSession>(session_handle.path());
    if (!session) {
        qCWarning(REMOTEDESKTOP) << "Tried to call NotifyPointerAxisDiscrete on non-existing session " << session_handle.path();
        return;
    }

    qCWarning(REMOTEDESKTOP) << "Touch injection is not supported by the wlr virtual input protocols";
}

void RemoteDesktopPortal::NotifyTouchMotion(const QDBusObjectPath &session_handle, const QVariantMap &options, uint stream, uint slot, double x, double y)
{
    Q_UNUSED(options)
    Q_UNUSED(stream)

    RemoteDesktopSession *session = Session::getSession<RemoteDesktopSession>(session_handle.path());
    if (!session) {
        qCWarning(REMOTEDESKTOP) << "Tried to call NotifyPointerAxisDiscrete on non-existing session " << session_handle.path();
        return;
    }

    qCWarning(REMOTEDESKTOP) << "Touch injection is not supported by the wlr virtual input protocols";
}

void RemoteDesktopPortal::NotifyTouchUp(const QDBusObjectPath &session_handle, const QVariantMap &options, uint slot)
{
    Q_UNUSED(options)

    RemoteDesktopSession *session = Session::getSession<RemoteDesktopSession>(session_handle.path());
    if (!session) {
        qCWarning(REMOTEDESKTOP) << "Tried to call NotifyPointerAxisDiscrete on non-existing session " << session_handle.path();
        return;
    }

    qCWarning(REMOTEDESKTOP) << "Touch injection is not supported by the wlr virtual input protocols";
}

QDBusUnixFileDescriptor
RemoteDesktopPortal::ConnectToEIS(const QDBusObjectPath &session_handle, const QString &app_id, const QVariantMap &options, const QDBusMessage &message)
{
    Q_UNUSED(options)

    RemoteDesktopSession *session = Session::getSession<RemoteDesktopSession>(session_handle.path());
    if (!session || session->appId() != app_id) {
        qCWarning(REMOTEDESKTOP) << "Tried to call ConnectToEIS on non-existing session" << session_handle.path();
        message.setDelayedReply(true);
        QDBusConnection::sessionBus().send(message.createErrorReply(QDBusError::InvalidArgs, QStringLiteral("Unknown remote desktop session")));
        return {};
    }

    message.setDelayedReply(true);
    QDBusConnection::sessionBus().send(message.createErrorReply(QDBusError::NotSupported, QStringLiteral("EIS is not supported; use Notify methods")));
    qCWarning(REMOTEDESKTOP) << "ConnectToEIS is unavailable when using wlr virtual input protocols";
    return {};
}
