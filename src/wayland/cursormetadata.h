// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <QImage>
#include <utility>
#include <spa/buffer/buffer.h>
#include <spa/buffer/meta.h>

struct CursorMetadata
{
    static constexpr int maxSide = 512;
    static constexpr int headerSize = sizeof(spa_meta_cursor) + sizeof(spa_meta_bitmap);
    static constexpr int maxSize = headerSize + maxSide * maxSide * 4;

    void setVisible(bool value)
    {
        visible = value;
        invalidate();
    }

    void setImage(QImage pixels, QPoint newHotspot)
    {
        image = std::move(pixels);
        hotspot = newHotspot;
        invalidate();
    }

    void invalidate() { lastCapacity = 0; }
    bool write(spa_meta *meta);

    QPoint position;

private:
    QPoint hotspot;
    QImage image;
    bool visible = false;
    QPoint scaledHotspot;
    uint32_t lastCapacity = 0;
};
