// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "cursorcapture.h"
#include "loggings.h"
#include "screencastcontext.h"

CursorCapture::CursorCapture(ScreenCastContext *context, ext_image_copy_capture_cursor_session_v1 *handle)
    : m_context(context)
    , m_cursor(handle)
    , m_session(m_cursor.get_capture_session())
{
    m_update.setSingleShot(true);
    connect(&m_update, &QTimer::timeout, this, &CursorCapture::changed);
    connect(&m_cursor, &ImageCopyCaptureCursorSession::enter, this, [this] {
        qCDebug(SCREENCAST) << "cursor: enter";
        m_state.setVisible(true);
        scheduleUpdate();
    });
    connect(&m_cursor, &ImageCopyCaptureCursorSession::leave, this, [this] {
        qCDebug(SCREENCAST) << "cursor: leave";
        m_state.setVisible(false);
        scheduleUpdate();
    });
    connect(&m_cursor, &ImageCopyCaptureCursorSession::positionChanged, this, [this](int x, int y) {
        m_state.position = QPoint(x, y);
        scheduleUpdate();
    });
    connect(&m_cursor, &ImageCopyCaptureCursorSession::hotspotChanged, this, [this](int x, int y) {
        m_pendingHotspot = QPoint(x, y);
        qCDebug(SCREENCAST) << "cursor: pending hotspot" << m_pendingHotspot;
    });
    connect(&m_session, &ImageCopyCaptureSession::bufferSizeChanged, this, [this](uint32_t w, uint32_t h) {
        if (w <= CursorMetadata::maxSide && h <= CursorMetadata::maxSide)
            m_pending.size = QSize(w, h);
    });
    connect(&m_session, &ImageCopyCaptureSession::shmFormatChanged, this, [this](uint32_t format) {
        m_pending.shmFormats.append(format);
    });
    connect(&m_session, &ImageCopyCaptureSession::dmabufDeviceChanged, this, [this](wl_array *array) {
        dev_t device;
        if (array->size == sizeof(device)) {
            memcpy(&device, array->data, sizeof(device));
            m_pending.device = device;
        }
    });
    connect(&m_session, &ImageCopyCaptureSession::dmabufFormatChanged, this, [this](uint32_t format, wl_array *array) {
        if (!array->size || array->size % sizeof(uint64_t))
            return;
        QList<uint64_t> modifiers;
        modifiers.resize(array->size / sizeof(uint64_t));
        memcpy(modifiers.data(), array->data, array->size);
        m_pending.dmaFormats.append(CursorConstraints::DmaFormat{format, std::move(modifiers)});
    });
    connect(&m_session, &ImageCopyCaptureSession::done, this, [this] {
        qCDebug(SCREENCAST) << "cursor: constraints" << m_pending.size
                            << "DMABUF formats" << m_pending.dmaFormats.size()
                            << "SHM formats" << m_pending.shmFormats.size();
        m_constraints = std::exchange(m_pending, CursorConstraints{});
        m_reconfigure = true;
        capture();
    });
    connect(&m_session, &ImageCopyCaptureSession::stopped, this, [this] {
        qCDebug(SCREENCAST) << "cursor: session stopped";
        m_stopped = true;
        releaseFrame();
        m_buffer.reset();
        m_state.setImage({}, {});
        scheduleUpdate();
    });
}

CursorCapture::~CursorCapture()
{
    releaseFrame();
    m_session.destroy();
    m_cursor.destroy();
}

void CursorCapture::refresh()
{
    m_state.invalidate();
    scheduleUpdate();
}

void CursorCapture::scheduleUpdate()
{
    m_dirty = true;
    if (!m_update.isActive())
        m_update.start(0);
}

bool CursorCapture::write(spa_buffer *buffer)
{
    auto *meta = spa_buffer_find_meta(buffer, SPA_META_Cursor);
    if (!m_state.write(meta)) {
        qCDebug(SCREENCAST) << "cursor: failed to write metadata, capacity" << (meta ? meta->size : 0);
        return false;
    }
    if (m_dirty) {
        const auto *cursor = static_cast<const spa_meta_cursor *>(meta->data);
        qCDebug(SCREENCAST, "cursor: metadata position (%d, %d) hotspot (%d, %d) bitmap offset %u",
                cursor->position.x, cursor->position.y, cursor->hotspot.x, cursor->hotspot.y, cursor->bitmap_offset);
    }
    m_update.stop();
    m_dirty = false;
    return true;
}

void CursorCapture::releaseFrame()
{
    if (m_frame) {
        m_frame->destroy();
        m_frame->deleteLater();
        m_frame = nullptr;
    }
}

void CursorCapture::capture()
{
    if (m_stopped || m_frame || !m_context)
        return;

    if (m_reconfigure) {
        m_buffer = CursorBuffer::create(m_context, m_constraints);
        m_reconfigure = false;
        if (!m_buffer) {
            if (m_constraints.size.isEmpty() || (m_constraints.dmaFormats.isEmpty() && m_constraints.shmFormats.isEmpty()))
                qCDebug(SCREENCAST) << "cursor: incomplete compositor constraints, buffer allocation skipped";
            else
                qCDebug(SCREENCAST) << "cursor: no usable buffer for advertised formats";
            m_state.setImage({}, {});
            scheduleUpdate();
            return;
        }
        qCDebug(SCREENCAST, "cursor: width %u height %u fourcc 0x%08x planes %d",
                m_buffer->width, m_buffer->height, m_buffer->format, m_buffer->planeCount);
        for (int i = 0; i < m_buffer->planeCount; ++i) {
            qCDebug(SCREENCAST, "cursor: plane %d fd %d size %u stride %u offset %u",
                    i, m_buffer->fd[i], m_buffer->size[i], m_buffer->stride[i], m_buffer->offset[i]);
        }
    }
    if (!m_buffer)
        return;

    m_frame = new ImageCopyCaptureFrame(m_session.create_frame(), this);
    connect(m_frame, &ImageCopyCaptureFrame::ready, this, &CursorCapture::frameReady);
    connect(m_frame, &ImageCopyCaptureFrame::failed, this, &CursorCapture::frameFailed);
    m_frame->attach_buffer(m_buffer->buffer);
    m_frame->damage_buffer(0, 0, m_constraints.size.width(), m_constraints.size.height());
    qCDebug(SCREENCAST) << "cursor: capture frame" << m_frame;
    m_frame->capture();
}

void CursorCapture::frameReady()
{
    auto image = m_buffer->image();
    qCDebug(SCREENCAST) << "cursor: frame ready" << m_frame << "image" << image.size()
                        << "hotspot" << m_pendingHotspot;
    if (image.isNull())
        qCDebug(SCREENCAST) << "cursor: failed to read image";
    releaseFrame();
    if (!image.isNull()) {
        m_state.setImage(std::move(image), m_pendingHotspot);
        scheduleUpdate();
    } else if (!m_reconfigure) {
        m_constraints.dmaFormats.clear();
        m_reconfigure = true;
    }
    capture();
}

void CursorCapture::frameFailed(uint32_t reason)
{
    releaseFrame();
    qCDebug(SCREENCAST) << "cursor: frame failed, reason" << reason;
    if (reason == EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED)
        return;
    if (!m_reconfigure && !m_constraints.shmFormats.isEmpty() && !m_constraints.dmaFormats.isEmpty()) {
        m_constraints.dmaFormats.clear();
        m_reconfigure = true;
    }
    QTimer::singleShot(50, this, &CursorCapture::capture);
}
