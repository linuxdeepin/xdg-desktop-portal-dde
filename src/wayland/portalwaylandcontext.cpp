// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "portalwaylandcontext.h"
#include "../globalshortcut.h"
#include "screenshotportal.h"
#include "screencastportal.h"
#include "wallpaper.h"
#include "remotedesktopportal.h"

#include <QGuiApplication>
#include <qpa/qplatformintegration.h>
#include <private/qwaylandintegration_p.h>
#include <private/qguiapplication_p.h>
#include <QTimer>

using namespace QtWaylandClient;

PortalWaylandContext::PortalWaylandContext(QObject *parent)
    : QObject(parent)
    , QDBusContext()
    , m_screenCopyManager(new ScreenCopyManager(this))
    , m_treelandCaptureManager(new TreeLandCaptureManager(this))
{
    new ScreenshotPortalWayland(this);
    new ScreencastPortalWayland(this);
    new RemoteDesktopPortal(this);
    new WallPaperPortal(this);
    new GlobalShortcutPortal(this);
}
