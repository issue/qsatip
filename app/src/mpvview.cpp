// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "mpvview.h"

#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>

#include <mpv/render_gl.h>

namespace {

void *getProcAddress(void *, const char *name)
{
    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    return ctx ? reinterpret_cast<void *>(ctx->getProcAddress(QByteArray(name))) : nullptr;
}

class MpvRenderer : public QQuickFramebufferObject::Renderer
{
public:
    MpvRenderer(MpvView *view, mpv_handle *mpv) : m_view(view), m_mpv(mpv) {}

    ~MpvRenderer() override
    {
        if (m_ctx)
            mpv_render_context_free(m_ctx);
    }

    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override
    {
        if (!m_ctx) {
            mpv_opengl_init_params gl{&getProcAddress, nullptr};
            mpv_render_param params[] = {
                {MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
                {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
                {MPV_RENDER_PARAM_INVALID, nullptr},
            };
            if (mpv_render_context_create(&m_ctx, m_mpv, params) < 0)
                qFatal("mpv_render_context_create failed");
            mpv_render_context_set_update_callback(
                m_ctx,
                [](void *view) {
                    QMetaObject::invokeMethod(static_cast<MpvView *>(view), &QQuickItem::update, Qt::QueuedConnection);
                },
                m_view);
            // mpv times frames by when they reach the screen.
            mpv_render_context *ctx = m_ctx;
            QObject::connect(m_view->window(), &QQuickWindow::frameSwapped, m_view->window(),
                             [ctx] { mpv_render_context_report_swap(ctx); }, Qt::DirectConnection);
        }
        return QQuickFramebufferObject::Renderer::createFramebufferObject(size);
    }

    void render() override
    {
        QOpenGLFramebufferObject *fbo = framebufferObject();
        mpv_opengl_fbo target{static_cast<int>(fbo->handle()), fbo->width(), fbo->height(), 0};
        int flip = 0;
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_OPENGL_FBO, &target},
            {MPV_RENDER_PARAM_FLIP_Y, &flip},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        mpv_render_context_render(m_ctx, params);
        QQuickOpenGLUtils::resetOpenGLState();
    }

private:
    MpvView *m_view;
    mpv_handle *m_mpv;
    mpv_render_context *m_ctx = nullptr;
};

}

MpvView::MpvView(QQuickItem *parent) : QQuickFramebufferObject(parent) {}

void MpvView::setPlayer(MpvPlayer *player)
{
    if (player == m_player)
        return;
    // The render context belongs to one player; it is made on first draw.
    if (m_player)
        qWarning("MpvView: the player can only be set once");
    m_player = player;
    emit playerChanged();
    update();
}

QQuickFramebufferObject::Renderer *MpvView::createRenderer() const
{
    window()->setPersistentGraphics(true);
    window()->setPersistentSceneGraph(true);
    m_player->initialize();
    return new MpvRenderer(const_cast<MpvView *>(this), m_player->handle());
}
