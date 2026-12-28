// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <gbm.h>

class ScreenCastContext;
struct wl_buffer;

class CaptureBuffer
{
public:
    CaptureBuffer(uint32_t width, uint32_t height, uint32_t format);
    ~CaptureBuffer();
    CaptureBuffer(const CaptureBuffer &) = delete;
    CaptureBuffer &operator=(const CaptureBuffer &) = delete;

    bool initShm(ScreenCastContext *context, uint32_t stride);
    gbm_bo *allocateBo(gbm_device *device, uint64_t modifier, bool forceLinear) const;
    bool initDmaBuf(ScreenCastContext *context, gbm_bo *bo, uint64_t modifier);

    const uint32_t width;
    const uint32_t height;
    const uint32_t format;
    wl_buffer *buffer = nullptr;
    int planeCount = 0;
    int fd[GBM_MAX_PLANES] = {};
    uint32_t size[GBM_MAX_PLANES] = {};
    uint32_t stride[GBM_MAX_PLANES] = {};
    uint32_t offset[GBM_MAX_PLANES] = {};
};
