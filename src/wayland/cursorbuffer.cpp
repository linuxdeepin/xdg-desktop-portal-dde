// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "cursorbuffer.h"
#include "loggings.h"
#include "pipewireutils.h"
#include "screencastcontext.h"

#include <drm_fourcc.h>
#include <sys/mman.h>
#include <unistd.h>

static bool supportsCursorFormat(uint32_t format)
{
    return format == DRM_FORMAT_ARGB8888 || format == DRM_FORMAT_ABGR8888;
}

CursorBuffer::~CursorBuffer()
{
    if (m_bo)
        gbm_bo_destroy(m_bo);

    if (m_device) {
        const int fd = gbm_device_get_fd(m_device);
        gbm_device_destroy(m_device);
        close(fd);
    }

    if (m_data)
        munmap(m_data, size[0]);
}

QImage CursorBuffer::image() const
{
    const auto pixelFormat = format == DRM_FORMAT_ARGB8888
        ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGBA8888_Premultiplied;
    uint32_t bytesPerLine = stride[0];
    void *mapping = nullptr;
    void *data = m_data;
    if (m_bo) {
        data = gbm_bo_map(m_bo, 0, 0, width, height, GBM_BO_TRANSFER_READ, &bytesPerLine, &mapping);
        if (!data || data == MAP_FAILED)
            return {};
    }

    QImage pixels(static_cast<const uchar *>(data), width, height, bytesPerLine, pixelFormat);
    QImage result = pixels.convertToFormat(QImage::Format_RGBA8888);
    if (m_bo)
        gbm_bo_unmap(m_bo, mapping);

    return result;
}

std::unique_ptr<CursorBuffer> CursorBuffer::create(ScreenCastContext *context, const CursorConstraints &constraints)
{
    const auto size = constraints.size;
    if (size.isEmpty())
        return {};

    drmDevice *drm = nullptr;
    if (context->linuxDmaBufInterfaceActive() && constraints.device && !constraints.dmaFormats.isEmpty()
        && drmGetDeviceFromDevId(*constraints.device, 0, &drm) == 0) {
        gbm_device *device = ScreenCastContext::createGBMDeviceFromDRMDevice(drm);
        drmFreeDevice(&drm);
        for (const auto &format : constraints.dmaFormats) {
            if (!device)
                break;

            if (!supportsCursorFormat(format.fourcc))
                continue;

            for (const auto modifier : format.modifiers) {
                auto buffer = std::make_unique<CursorBuffer>(size.width(), size.height(), format.fourcc);
                buffer->m_bo = buffer->allocateBo(device, modifier, true);
                if (!buffer->m_bo)
                    continue;

                uint32_t stride;
                void *mapping;
                void *data = gbm_bo_map(buffer->m_bo, 0, 0, buffer->width, buffer->height,
                                        GBM_BO_TRANSFER_READ, &stride, &mapping);
                if (!data || data == MAP_FAILED)
                    continue;

                gbm_bo_unmap(buffer->m_bo, mapping);
                if (buffer->initDmaBuf(context, buffer->m_bo, modifier)) {
                    qCDebug(SCREENCAST) << "cursor: buffer type DMABUF, modifier" << Qt::hex << modifier;
                    buffer->m_device = device;
                    return buffer;
                }
            }
        }
        if (device) {
            const int fd = gbm_device_get_fd(device);
            gbm_device_destroy(device);
            close(fd);
        }
    }

    for (auto format : constraints.shmFormats) {
        const auto fourcc = PipeWireutils::drmFormatfromWLShmFormat(wl_shm_format(format));
        if (!supportsCursorFormat(fourcc))
            continue;

        auto buffer = std::make_unique<CursorBuffer>(size.width(), size.height(), fourcc);

        if (!buffer->initShm(context, size.width() * 4))
            continue;

        void *data = mmap(nullptr, buffer->size[0], PROT_READ, MAP_SHARED, buffer->fd[0], 0);
        if (data != MAP_FAILED) {
            qCDebug(SCREENCAST) << "cursor: buffer type SHM";
            buffer->m_data = data;
            return buffer;
        }
    }

    return {};
}
