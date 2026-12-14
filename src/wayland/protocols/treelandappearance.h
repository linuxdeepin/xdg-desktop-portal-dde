// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include "qwayland-treeland-appearance-unstable-v1.h"

#include <QtWaylandClient/QWaylandClientExtension>
#include <QColor>

// Observer for the compositor-managed appearance settings.
class TreelandAppearance : public QWaylandClientExtensionTemplate<TreelandAppearance>
                         , public QtWayland::treeland_appearance_v1
{
    Q_OBJECT

public:
    static constexpr int InterfaceVersion = 1;

    TreelandAppearance();
    ~TreelandAppearance() override;

Q_SIGNALS:
    void colorSchemeChanged(uint32_t scheme);
    void accentColorChanged(const QColor &color);

protected:
    void treeland_appearance_v1_color_scheme(uint32_t scheme) override;
    void treeland_appearance_v1_accent_color(uint32_t r, uint32_t g, uint32_t b) override;
};
