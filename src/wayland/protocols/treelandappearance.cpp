// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "treelandappearance.h"

TreelandAppearance::TreelandAppearance()
    : QWaylandClientExtensionTemplate<TreelandAppearance>(InterfaceVersion)
    , QtWayland::treeland_appearance_v1()
{
    initialize();
}

TreelandAppearance::~TreelandAppearance()
{
    destroy();
}

void TreelandAppearance::treeland_appearance_v1_color_scheme(uint32_t scheme)
{
    Q_EMIT colorSchemeChanged(scheme);
}

void TreelandAppearance::treeland_appearance_v1_accent_color(uint32_t r, uint32_t g, uint32_t b)
{
    Q_EMIT accentColorChanged(QColor(int(r), int(g), int(b)));
}
