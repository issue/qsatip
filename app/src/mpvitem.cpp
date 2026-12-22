// SPDX-License-Identifier: GPL-3.0-or-later
#include "mpvitem.h"

#include "mpvsource.h"

#include <QLoggingCategory>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>

#include <mpv/client.h>
#include <mpv/render_gl.h>

Q_LOGGING_CATEGORY(lcMpv, "qsatip.mpv", QtWarningMsg)

namespace {

void *getProcAddress(void *, const char *name)
{
    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    return ctx ? reinterpret_cast<void *>(ctx->getProcAddress(QByteArray(name))) : nullptr;
}

}

class MpvRenderer : public QQuickFramebufferObject::Renderer
{
public:
    explicit MpvRenderer(MpvItem *item) : m_item(item) {}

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
            if (mpv_render_context_create(&m_ctx, m_item->m_mpv, params) < 0)
                qFatal("mpv_render_context_create failed");
            mpv_render_context_set_update_callback(
                m_ctx,
                [](void *item) {
                    QMetaObject::invokeMethod(static_cast<MpvItem *>(item), &QQuickItem::update, Qt::QueuedConnection);
                },
                m_item);
            // mpv times frames by when they reach the screen.
            mpv_render_context *ctx = m_ctx;
            QObject::connect(m_item->window(), &QQuickWindow::frameSwapped, m_item->window(),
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
    MpvItem *m_item;
    mpv_render_context *m_ctx = nullptr;
};

MpvItem::MpvItem(QQuickItem *parent) : QQuickFramebufferObject(parent)
{
    m_mpv = mpv_create();
    if (!m_mpv)
        qFatal("mpv_create failed");

    mpv_set_option_string(m_mpv, "vo", "libmpv");
    mpv_set_option_string(m_mpv, "hwdec", "auto-safe");
    mpv_set_option_string(m_mpv, "deinterlace", "auto");
    mpv_set_option_string(m_mpv, "sub-auto", "no");
    mpv_set_option_string(m_mpv, "sid", "auto");
    mpv_set_option_string(m_mpv, "keep-open", "yes");
    mpv_set_option_string(m_mpv, "osc", "no");
    mpv_set_option_string(m_mpv, "input-default-bindings", "no");
    // Start faster on live TS.
    mpv_set_option_string(m_mpv, "demuxer-lavf-analyzeduration", "1");
    mpv_set_option_string(m_mpv, "demuxer-lavf-probesize", "1000000");
    mpv_request_log_messages(m_mpv, "error");

    if (mpv_initialize(m_mpv) < 0)
        qFatal("mpv_initialize failed");

    MpvSource::install(m_mpv);
    for (const char *name : {"video-params", "track-list", "hwdec-current"})
        mpv_observe_property(m_mpv, 0, name, MPV_FORMAT_NONE);

    mpv_set_wakeup_callback(
        m_mpv,
        [](void *item) {
            QMetaObject::invokeMethod(static_cast<MpvItem *>(item), &MpvItem::handleEvents, Qt::QueuedConnection);
        },
        this);
}

MpvItem::~MpvItem()
{
    mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
    mpv_terminate_destroy(m_mpv);
}

QQuickFramebufferObject::Renderer *MpvItem::createRenderer() const
{
    window()->setPersistentGraphics(true);
    window()->setPersistentSceneGraph(true);
    return new MpvRenderer(const_cast<MpvItem *>(this));
}

void MpvItem::load(const QString &url)
{
    setVideoRunning(false);
    command({QStringLiteral("loadfile"), url});
}

void MpvItem::stop()
{
    setVideoRunning(false);
    command({QStringLiteral("stop")});
}

void MpvItem::command(const QStringList &args)
{
    QList<QByteArray> utf8;
    for (const QString &a : args)
        utf8.append(a.toUtf8());
    QList<const char *> argv;
    for (const QByteArray &a : std::as_const(utf8))
        argv.append(a.constData());
    argv.append(nullptr);
    const int err = mpv_command(m_mpv, argv.data());
    if (err < 0)
        qCWarning(lcMpv) << "command" << args << "failed:" << mpv_error_string(err);
}

void MpvItem::setMpvProperty(const QString &name, const QString &value)
{
    mpv_set_property_string(m_mpv, name.toUtf8().constData(), value.toUtf8().constData());
}

QString MpvItem::mpvProperty(const QString &name) const
{
    char *s = mpv_get_property_string(m_mpv, name.toUtf8().constData());
    const QString result = s ? QString::fromUtf8(s) : QString();
    mpv_free(s);
    return result;
}

void MpvItem::setVideoRunning(bool running)
{
    if (running == m_videoRunning)
        return;
    m_videoRunning = running;
    emit videoRunningChanged();
}

void MpvItem::refreshInfo()
{
    const QString w = mpvProperty(QStringLiteral("video-params/w"));
    const QString h = mpvProperty(QStringLiteral("video-params/h"));
    const QString codec = mpvProperty(QStringLiteral("video-codec"));
    const QString hw = mpvProperty(QStringLiteral("hwdec-current"));
    QString info;
    if (!w.isEmpty())
        info = QStringLiteral("%1×%2 %3").arg(w, h, codec.section(u' ', 0, 0));
    if (!hw.isEmpty() && hw != u"no")
        info += QStringLiteral(" (%1)").arg(hw);
    if (info != m_videoInfo) {
        m_videoInfo = info;
        emit videoInfoChanged();
    }
}

void MpvItem::handleEvents()
{
    while (m_mpv) {
        mpv_event *event = mpv_wait_event(m_mpv, 0);
        switch (event->event_id) {
        case MPV_EVENT_NONE:
            return;
        case MPV_EVENT_LOG_MESSAGE: {
            auto *msg = static_cast<mpv_event_log_message *>(event->data);
            qCWarning(lcMpv).noquote() << msg->prefix << QString::fromUtf8(msg->text).trimmed();
            break;
        }
        case MPV_EVENT_PLAYBACK_RESTART:
            setVideoRunning(true);
            break;
        case MPV_EVENT_END_FILE: {
            auto *end = static_cast<mpv_event_end_file *>(event->data);
            if (end->reason == MPV_END_FILE_REASON_ERROR)
                emit playbackError(QString::fromUtf8(mpv_error_string(end->error)));
            break;
        }
        case MPV_EVENT_PROPERTY_CHANGE:
            refreshInfo();
            break;
        default:
            break;
        }
    }
}
