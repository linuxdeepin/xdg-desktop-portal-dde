// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include "cursorbuffer.h"
#include "cursormetadata.h"
#include "protocols/imagecopycapture.h"

#include <QPointer>
#include <QTimer>

class CursorCapture : public QObject
{
    Q_OBJECT
public:
    CursorCapture(ScreenCastContext *context, ext_image_copy_capture_cursor_session_v1 *handle);
    ~CursorCapture() override;

    bool hasUsableBuffer() const { return bool(m_buffer); }
    bool isDirty() const { return m_dirty; }
    void refresh();
    bool write(spa_buffer *buffer);

Q_SIGNALS:
    void changed();

private:
    void scheduleUpdate();
    void capture();
    void releaseFrame();
    void frameReady();
    void frameFailed(uint32_t reason);

private:
    QPointer<ScreenCastContext> m_context;
    ImageCopyCaptureCursorSession m_cursor;
    ImageCopyCaptureSession m_session;
    ImageCopyCaptureFrame *m_frame = nullptr;
    CursorConstraints m_pending;
    CursorConstraints m_constraints;
    std::unique_ptr<CursorBuffer> m_buffer;
    CursorMetadata m_state;
    QPoint m_pendingHotspot;
    QTimer m_update;
    bool m_dirty = false;
    bool m_reconfigure = false;
    bool m_stopped = false;
};
