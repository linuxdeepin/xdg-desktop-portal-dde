// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "capturebuffer.h"
#include "pipewireutils.h"
#include "screencastcontext.h"

#include <drm_fourcc.h>
#include <sys/mman.h>
#include <unistd.h>

CaptureBuffer::CaptureBuffer(uint32_t width, uint32_t height, uint32_t format)
    : width(width)
    , height(height)
    , format(format)
{
}

CaptureBuffer::~CaptureBuffer()
{
    if (buffer)
        wl_buffer_destroy(buffer);

    for (int i = 0; i < planeCount; ++i)
        close(fd[i]);
}

bool CaptureBuffer::initShm(ScreenCastContext *context, uint32_t bytesPerLine)
{
    if (!context->shmInterfaceActive() || !bytesPerLine || !height || height > INT_MAX / bytesPerLine)
        return false;

    fd[0] = memfd_create("portal-capture", MFD_CLOEXEC);
    if (fd[0] < 0)
        return false;

    planeCount = 1;
    stride[0] = bytesPerLine;
    size[0] = bytesPerLine * height;

    if (ftruncate(fd[0], size[0]) < 0)
        return false;

    buffer = context->createWLSHMBuffer(fd[0], PipeWireutils::wlShmFormatFromDRMFormat(format),
                                         width, height, bytesPerLine);

    return buffer != nullptr;
}

gbm_bo *CaptureBuffer::allocateBo(gbm_device *device, uint64_t modifier, bool forceLinear) const
{
    if (!device)
        return nullptr;

    uint32_t flags = GBM_BO_USE_RENDERING;
    if (modifier != DRM_FORMAT_MOD_INVALID) {
        gbm_bo *bo = gbm_bo_create_with_modifiers2(device, width, height, format, &modifier, 1, flags);
        if (bo || modifier != DRM_FORMAT_MOD_LINEAR)
            return bo;
    }

    if (forceLinear || modifier == DRM_FORMAT_MOD_LINEAR)
        flags |= GBM_BO_USE_LINEAR;

    return gbm_bo_create(device, width, height, format, flags);
}

bool CaptureBuffer::initDmaBuf(ScreenCastContext *context, gbm_bo *bo, uint64_t modifier)
{
    const int planes = gbm_bo_get_plane_count(bo);
    if (planes <= 0 || planes > GBM_MAX_PLANES || !context->linuxDmaBufInterfaceActive())
        return false;

    auto *params = context->m_linuxDmaBuf->create_params();
    if (!params)
        return false;

    for (int i = 0; i < planes; ++i) {
        fd[i] = gbm_bo_get_fd_for_plane(bo, i);
        if (fd[i] < 0) {
            zwp_linux_buffer_params_v1_destroy(params);
            return false;
        }
        ++planeCount;
        stride[i] = gbm_bo_get_stride_for_plane(bo, i);
        offset[i] = gbm_bo_get_offset(bo, i);
        zwp_linux_buffer_params_v1_add(params, fd[i], i, offset[i], stride[i],
                                       modifier >> 32, uint32_t(modifier));
    }

    buffer = zwp_linux_buffer_params_v1_create_immed(params, width, height, format, 0);
    zwp_linux_buffer_params_v1_destroy(params);

    return buffer != nullptr;
}
