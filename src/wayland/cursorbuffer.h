// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include "capturebuffer.h"

#include <QImage>
#include <QList>
#include <optional>
#include <memory>
#include <sys/types.h>

class ScreenCastContext;
struct wl_buffer;

struct CursorConstraints
{
    QSize size;
    std::optional<dev_t> device;
    QList<uint32_t> shmFormats;
    struct DmaFormat {
        uint32_t fourcc;
        QList<uint64_t> modifiers;
    };
    QList<DmaFormat> dmaFormats;
};

class CursorBuffer : public CaptureBuffer
{
public:
    static std::unique_ptr<CursorBuffer> create(ScreenCastContext *context, const CursorConstraints &constraints);
    using CaptureBuffer::CaptureBuffer;
    ~CursorBuffer();
    QImage image() const;

private:
    gbm_device *m_device = nullptr;
    gbm_bo *m_bo = nullptr;
    void *m_data = nullptr;
};
