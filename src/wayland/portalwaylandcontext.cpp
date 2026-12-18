// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "portalwaylandcontext.h"
#include "../globalshortcut.h"
#include "../settings.h"
#include "protocols/treelandappearance.h"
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

    auto *settings = new SettingsPortal(this);
    auto *appearance = new TreelandAppearance();
    appearance->setParent(this);
    connect(appearance, &TreelandAppearance::colorSchemeChanged, settings,
            [settings](uint32_t scheme) {
                settings->setColorScheme(
                        scheme == QtWayland::treeland_appearance_v1::color_scheme_dark
                                ? SettingsPortal::PreferDark
                                : SettingsPortal::PreferLight);
            });
    connect(appearance, &TreelandAppearance::accentColorChanged, settings,
            [settings](const QColor &color) { settings->setAccentColor(color); });
}
