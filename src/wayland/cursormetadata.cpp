// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "cursormetadata.h"
#include "loggings.h"

#include <cmath>
#include <spa/param/video/raw.h>

bool CursorMetadata::write(spa_meta *meta)
{
    if (!meta || !meta->data || meta->size < sizeof(spa_meta_cursor))
        return false;

    auto *cursor = static_cast<spa_meta_cursor *>(meta->data);
    *cursor = {};
    if (meta->size < headerSize)
        return false;

    cursor->id = 1;
    cursor->position = SPA_POINT(position.x(), position.y());
    cursor->hotspot = SPA_POINT(hotspot.x(), hotspot.y());
    if (lastCapacity == meta->size) {
        cursor->hotspot = SPA_POINT(scaledHotspot.x(), scaledHotspot.y());
        return true;
    }
    cursor->bitmap_offset = sizeof(*cursor);
    auto *bitmap = reinterpret_cast<spa_meta_bitmap *>(cursor + 1);
    *bitmap = {};
    bitmap->format = SPA_VIDEO_FORMAT_RGBA;

    if (!visible || image.isNull()) {
        qCDebug(SCREENCAST) << "cursor: hide bitmap";
        scaledHotspot = hotspot;
        lastCapacity = meta->size;
        return true;
    }

    QImage pixels = image;
    const auto capacity = meta->size - headerSize;
    if (pixels.sizeInBytes() > capacity) {
        if (capacity < 4)
            return false;
        const auto scale = std::sqrt(double(capacity / 4) / (image.width() * image.height()));
        const int width = qBound(1, int(image.width() * scale), int(capacity / 4));
        const int height = qBound(1, int(image.height() * scale), int(capacity / 4) / width);
        pixels = image.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (pixels.isNull() || pixels.sizeInBytes() > capacity)
            return false;
        cursor->hotspot = SPA_POINT(qRound(double(hotspot.x()) * width / image.width()),
                                    qRound(double(hotspot.y()) * height / image.height()));
    }

    bitmap->size = SPA_RECTANGLE(uint32_t(pixels.width()), uint32_t(pixels.height()));
    bitmap->stride = pixels.bytesPerLine();
    bitmap->offset = sizeof(*bitmap);
    scaledHotspot = QPoint(cursor->hotspot.x, cursor->hotspot.y);
    lastCapacity = meta->size;
    qCDebug(SCREENCAST) << "cursor: RGBA bitmap" << pixels.size() << "stride" << bitmap->stride
                        << "bytes" << pixels.sizeInBytes() << "capacity" << capacity;
    memcpy(bitmap + 1, pixels.constBits(), pixels.sizeInBytes());
    return true;
}
