// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "mpvitem.h"

#include "mpvsource.h"

#include <QDir>
#include <QFile>
#include <QLocale>
#include <QLoggingCategory>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QStorageInfo>

#include <mpv/client.h>
#include <mpv/render_gl.h>

#include <cmath>

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(lcMpv, "qsatip.mpv", QtWarningMsg)

namespace {

QVariant nodeValue(const mpv_node &node)
{
    switch (node.format) {
    case MPV_FORMAT_STRING:
        return QString::fromUtf8(node.u.string);
    case MPV_FORMAT_FLAG:
        return bool(node.u.flag);
    case MPV_FORMAT_INT64:
        return qlonglong(node.u.int64);
    case MPV_FORMAT_DOUBLE:
        return node.u.double_;
    default:
        return {};
    }
}

// "deu" -> "German"; DVB uses a few codes outside ISO 639 too.
QString languageName(const QString &codes)
{
    QStringList names;
    for (const QString &raw : codes.split(u',', Qt::SkipEmptyParts)) {
        const QString code = raw.trimmed().toLower();
        QString name;
        if (code == u"nar")
            name = MpvItem::tr("Audio description");
        else if (code == u"qaa")
            name = MpvItem::tr("Original language");
        else if (code == u"mul")
            name = MpvItem::tr("Several languages");
        else {
            const QLocale::Language lang = QLocale::codeToLanguage(code, QLocale::AnyLanguageCode);
            name = lang == QLocale::AnyLanguage ? raw.trimmed() : QLocale::languageToString(lang);
        }
        if (!names.contains(name))
            names << name;
    }
    return names.join(QStringLiteral(", "));
}

QString trackLabel(const QVariantMap &t)
{
    QStringList parts;
    const QString title = t.value(QStringLiteral("title")).toString();
    const QString lang = languageName(t.value(QStringLiteral("lang")).toString());
    if (!title.isEmpty())
        parts << title;
    if (!lang.isEmpty() && !title.contains(lang, Qt::CaseInsensitive))
        parts << lang;
    QString codec = t.value(QStringLiteral("codec")).toString().toUpper();
    if (codec == u"EAC3")
        codec = QStringLiteral("E-AC-3");
    else if (codec == u"AC3")
        codec = QStringLiteral("AC-3");
    else if (codec == u"DVB_SUBTITLE")
        codec = QStringLiteral("DVB");
    else if (codec == u"DVB_TELETEXT")
        codec = QStringLiteral("Teletext");
    const int channels = t.value(QStringLiteral("demux-channel-count")).toInt();
    QString detail = codec;
    if (channels > 2)
        detail += QStringLiteral(" %1.1").arg(channels - 1);
    if (!detail.isEmpty())
        parts << QStringLiteral("(%1)").arg(detail);
    if (parts.isEmpty())
        parts << QStringLiteral("#%1").arg(t.value(QStringLiteral("id")).toInt());
    return parts.join(u' ');
}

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
    // Broadcasts are never rotated; a damaged display orientation SEI would
    // otherwise turn the picture by a random angle.
    mpv_set_option_string(m_mpv, "video-rotate", "no");
    mpv_set_option_string(m_mpv, "deinterlace", "auto");
    mpv_set_option_string(m_mpv, "sub-auto", "no");
    mpv_set_option_string(m_mpv, "sid", "auto");
    applyLanguages();
    mpv_set_option_string(m_mpv, "keep-open", "yes");
    mpv_set_option_string(m_mpv, "osc", "no");
    mpv_set_option_string(m_mpv, "input-default-bindings", "no");
    // Start faster on live TS.
    mpv_set_option_string(m_mpv, "demuxer-lavf-analyzeduration", "1");
    mpv_set_option_string(m_mpv, "demuxer-lavf-probesize", "1000000");
    // The cache is the timeshift buffer: mpv reads on while paused and can
    // seek within what it holds, though the live stream itself cannot seek.
    mpv_set_option_string(m_mpv, "cache", "yes");
    mpv_set_option_string(m_mpv, "force-seekable", "yes");
    mpv_set_option_string(m_mpv, "demuxer-seekable-cache", "yes");
    mpv_set_option_string(m_mpv, "demuxer-cache-unlink-files", "immediate");
    // Do not stop to fill the cache at the live edge.
    mpv_set_option_string(m_mpv, "cache-pause", "no");
    applyCache();
    mpv_request_log_messages(m_mpv, "error");

    if (mpv_initialize(m_mpv) < 0)
        qFatal("mpv_initialize failed");

    MpvSource::install(m_mpv);
    for (const char *name : {"video-params", "hwdec-current"})
        mpv_observe_property(m_mpv, 0, name, MPV_FORMAT_NONE);
    mpv_observe_property(m_mpv, 2, "pause", MPV_FORMAT_FLAG);
    m_positionTimer = new QTimer(this);
    m_positionTimer->setInterval(500);
    connect(m_positionTimer, &QTimer::timeout, this, &MpvItem::refreshPosition);
    m_positionTimer->start();
    // Userdata 1: the track lists.
    for (const char *name : {"track-list", "aid", "sid"})
        mpv_observe_property(m_mpv, 1, name, MPV_FORMAT_NONE);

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

void MpvItem::applyCache()
{
    QByteArray bytes = "150MiB";
    QByteArray back = "100MiB";
    const bool disk = m_timeshiftMinutes > 0;
    if (disk) {
        // About 12 Mbit/s, an HD channel.
        const qint64 size = qint64(m_timeshiftMinutes) * 60 * 1500 * 1000;
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/timeshift"_s;
        QDir().mkpath(dir);
        // Leave room on the disk.
        const qint64 room = QStorageInfo(dir).bytesAvailable() / 2;
        const qint64 use = room > 0 ? qMin(size, room) : size;
        bytes = back = QByteArray::number(use);
        mpv_set_option_string(m_mpv, "demuxer-cache-dir", QFile::encodeName(dir).constData());
    }
    mpv_set_option_string(m_mpv, "cache-on-disk", disk ? "yes" : "no");
    // Forward: what comes in while paused. Back: what can be rewound.
    mpv_set_option_string(m_mpv, "demuxer-max-bytes", bytes.constData());
    mpv_set_option_string(m_mpv, "demuxer-max-back-bytes", back.constData());
}

void MpvItem::setTimeshiftMinutes(int minutes)
{
    minutes = qBound(0, minutes, 240);
    if (minutes == m_timeshiftMinutes)
        return;
    m_timeshiftMinutes = minutes;
    applyCache();
    emit timeshiftChanged();
}

void MpvItem::setPaused(bool paused)
{
    int flag = paused ? 1 : 0;
    mpv_set_property(m_mpv, "pause", MPV_FORMAT_FLAG, &flag);
}

void MpvItem::seekBy(double seconds)
{
    if (m_live) {
        seekTo(m_position + seconds);
        return;
    }
    command({u"seek"_s, QString::number(seconds), u"relative"_s});
}

void MpvItem::seekTo(double seconds)
{
    double target = seconds;
    if (m_live) {
        if (m_bufferEnd <= m_bufferStart)
            return;
        // Not to the very end: there is nothing to show past it yet.
        target = qBound(m_bufferStart, seconds, qMax(m_bufferStart, m_bufferEnd - 1.0));
    }
    command({u"seek"_s, QString::number(target, 'f', 3), u"absolute"_s});
    m_position = target;
    emit positionChanged();
}

void MpvItem::goLive()
{
    if (m_live && m_bufferEnd > m_bufferStart)
        seekTo(m_bufferEnd);
    setPaused(false);
}

void MpvItem::refreshPosition()
{
    if (!m_videoRunning) {
        if (m_position != 0 || m_bufferEnd != 0 || m_duration != 0) {
            m_position = m_bufferStart = m_bufferEnd = m_duration = 0;
            emit positionChanged();
        }
        return;
    }
    double pos = 0, duration = 0;
    mpv_get_property(m_mpv, "time-pos", MPV_FORMAT_DOUBLE, &pos);
    if (mpv_get_property(m_mpv, "duration", MPV_FORMAT_DOUBLE, &duration) < 0)
        duration = 0;
    double start = 0, end = 0;
    mpv_node state;
    if (mpv_get_property(m_mpv, "demuxer-cache-state", MPV_FORMAT_NODE, &state) >= 0) {
        if (state.format == MPV_FORMAT_NODE_MAP) {
            for (int i = 0; i < state.u.list->num; ++i) {
                if (qstrcmp(state.u.list->keys[i], "seekable-ranges") != 0)
                    continue;
                const mpv_node &ranges = state.u.list->values[i];
                if (ranges.format != MPV_FORMAT_NODE_ARRAY)
                    continue;
                // The range that holds the playback position, else the last.
                for (int r = 0; r < ranges.u.list->num; ++r) {
                    const mpv_node &range = ranges.u.list->values[r];
                    if (range.format != MPV_FORMAT_NODE_MAP)
                        continue;
                    double s = 0, e = 0;
                    for (int k = 0; k < range.u.list->num; ++k) {
                        const QVariant v = nodeValue(range.u.list->values[k]);
                        if (qstrcmp(range.u.list->keys[k], "start") == 0)
                            s = v.toDouble();
                        else if (qstrcmp(range.u.list->keys[k], "end") == 0)
                            e = v.toDouble();
                    }
                    start = s;
                    end = e;
                    if (s <= pos && pos <= e)
                        break;
                }
            }
        }
        mpv_free_node_contents(&state);
    }
    if (pos != m_position || start != m_bufferStart || end != m_bufferEnd || duration != m_duration) {
        m_position = pos;
        m_bufferStart = start;
        m_bufferEnd = end;
        m_duration = duration;
        emit positionChanged();
    }
}

void MpvItem::load(const QString &url)
{
    setVideoRunning(false);
    setPaused(false);
    m_live = url.startsWith(u"satip://");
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
            if (event->reply_userdata == 2) {
                auto *prop = static_cast<mpv_event_property *>(event->data);
                const bool p = prop->format == MPV_FORMAT_FLAG && *static_cast<int *>(prop->data);
                if (p != m_paused) {
                    m_paused = p;
                    emit playStateChanged();
                }
            } else if (event->reply_userdata == 1)
                refreshTracks();
            else
                refreshInfo();
            break;
        default:
            break;
        }
    }
}

void MpvItem::refreshTracks()
{
    QVariantList audio;
    QVariantList subs;
    mpv_node list;
    if (mpv_get_property(m_mpv, "track-list", MPV_FORMAT_NODE, &list) >= 0) {
        if (list.format == MPV_FORMAT_NODE_ARRAY) {
            for (int i = 0; i < list.u.list->num; ++i) {
                const mpv_node &track = list.u.list->values[i];
                if (track.format != MPV_FORMAT_NODE_MAP)
                    continue;
                QVariantMap t;
                for (int k = 0; k < track.u.list->num; ++k)
                    t.insert(QString::fromUtf8(track.u.list->keys[k]), nodeValue(track.u.list->values[k]));
                const QVariantMap entry{{QStringLiteral("id"), t.value(QStringLiteral("id"))},
                                        {QStringLiteral("label"), trackLabel(t)},
                                        {QStringLiteral("selected"), t.value(QStringLiteral("selected"))}};
                const QString type = t.value(QStringLiteral("type")).toString();
                if (type == u"audio")
                    audio << entry;
                else if (type == u"sub")
                    subs << entry;
            }
        }
        mpv_free_node_contents(&list);
    }
    if (audio != m_audioTracks || subs != m_subtitleTracks) {
        qCDebug(lcMpv) << "audio" << audio << "subtitles" << subs;
        m_audioTracks = audio;
        m_subtitleTracks = subs;
        emit tracksChanged();
    }
}

void MpvItem::selectAudio(int id)
{
    setMpvProperty(QStringLiteral("aid"), QString::number(id));
}

void MpvItem::selectSubtitle(int id)
{
    setMpvProperty(QStringLiteral("sid"), id > 0 ? QString::number(id) : QStringLiteral("no"));
}

void MpvItem::cycleAudio()
{
    command({QStringLiteral("cycle"), QStringLiteral("aid")});
}

void MpvItem::cycleSubtitle()
{
    command({QStringLiteral("cycle"), QStringLiteral("sid")});
}

void MpvItem::setAspect(const QString &aspect)
{
    static const QStringList known{u"auto"_s, u"16:9"_s, u"4:3"_s, u"21:9"_s, u"stretch"_s};
    const QString value = known.contains(aspect) ? aspect : u"auto"_s;
    if (value == m_aspect)
        return;
    m_aspect = value;
    setMpvProperty(u"keepaspect"_s, value == u"stretch" ? u"no"_s : u"yes"_s);
    setMpvProperty(u"video-aspect-override"_s, value == u"auto" || value == u"stretch" ? u"-1"_s
                                               : value == u"21:9"                   ? u"2.35"_s
                                                                                     : value);
    emit pictureChanged();
}

void MpvItem::setFill(bool fill)
{
    if (fill == m_fill)
        return;
    m_fill = fill;
    setMpvProperty(u"panscan"_s, fill ? u"1.0"_s : u"0.0"_s);
    emit pictureChanged();
}

void MpvItem::setZoom(int zoom)
{
    zoom = qBound(0, zoom, 10);
    if (zoom == m_zoom)
        return;
    m_zoom = zoom;
    // video-zoom is a power of two.
    setMpvProperty(u"video-zoom"_s, QString::number(std::log2(1.0 + zoom / 10.0)));
    emit pictureChanged();
}

void MpvItem::setDeinterlace(const QString &mode)
{
    const QString value = mode == u"yes" || mode == u"no" ? mode : u"auto"_s;
    if (value == m_deinterlace)
        return;
    m_deinterlace = value;
    setMpvProperty(u"deinterlace"_s, value);
    emit pictureChanged();
}

void MpvItem::setHardwareDecoding(bool on)
{
    if (on == m_hwdec)
        return;
    m_hwdec = on;
    setMpvProperty(u"hwdec"_s, on ? u"auto-safe"_s : u"no"_s);
    emit pictureChanged();
    refreshInfo();
}

namespace {

// Both ISO 639-2 forms, B ("ger") and T ("deu"), are in use on air.
QStringList languageCodes(const QString &code)
{
    static const QHash<QString, QString> other{
        {u"deu"_s, u"ger"_s}, {u"fra"_s, u"fre"_s}, {u"nld"_s, u"dut"_s}, {u"ces"_s, u"cze"_s},
        {u"slk"_s, u"slo"_s}, {u"ron"_s, u"rum"_s}, {u"ell"_s, u"gre"_s}, {u"sqi"_s, u"alb"_s},
        {u"isl"_s, u"ice"_s}, {u"zho"_s, u"chi"_s}, {u"fas"_s, u"per"_s}, {u"mkd"_s, u"mac"_s}};
    QStringList codes{code};
    if (other.contains(code))
        codes << other.value(code);
    const QLocale locale(QLocale::codeToLanguage(code, QLocale::ISO639Part2));
    if (locale.language() != QLocale::C)
        codes << QLocale::languageToCode(locale.language(), QLocale::ISO639Part1);
    codes.removeAll(QString());
    return codes;
}

}

void MpvItem::applyLanguages()
{
    QString audio = m_audioLanguage;
    if (audio.isEmpty())
        audio = QLocale::languageToCode(QLocale::system().language(), QLocale::ISO639Part2T);
    QStringList alang = languageCodes(audio);
    alang << u"eng"_s << u"en"_s;
    alang.removeDuplicates();
    mpv_set_option_string(m_mpv, "alang", alang.join(u',').toUtf8().constData());
    const QStringList slang = m_subtitleLanguage.isEmpty() ? QStringList() : languageCodes(m_subtitleLanguage);
    mpv_set_option_string(m_mpv, "slang", slang.join(u',').toUtf8().constData());
}

void MpvItem::setAudioLanguage(const QString &code)
{
    if (code == m_audioLanguage)
        return;
    m_audioLanguage = code;
    applyLanguages();
    emit languagesChanged();
}

void MpvItem::setSubtitleLanguage(const QString &code)
{
    if (code == m_subtitleLanguage)
        return;
    m_subtitleLanguage = code;
    applyLanguages();
    emit languagesChanged();
}

void MpvItem::setAudioDevice(const QString &device)
{
    const QString value = device.isEmpty() ? u"auto"_s : device;
    if (value == m_audioDevice)
        return;
    m_audioDevice = value;
    setMpvProperty(u"audio-device"_s, value);
    emit audioDeviceChanged();
}

QVariantList MpvItem::audioDevices() const
{
    QVariantList result;
    mpv_node list;
    if (mpv_get_property(m_mpv, "audio-device-list", MPV_FORMAT_NODE, &list) < 0)
        return result;
    if (list.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < list.u.list->num; ++i) {
            const mpv_node &device = list.u.list->values[i];
            if (device.format != MPV_FORMAT_NODE_MAP)
                continue;
            QVariantMap m;
            for (int k = 0; k < device.u.list->num; ++k)
                m.insert(QString::fromUtf8(device.u.list->keys[k]), nodeValue(device.u.list->values[k]));
            result << m;
        }
    }
    mpv_free_node_contents(&list);
    return result;
}

QVariantList MpvItem::languageChoices() const
{
    static const char *codes[] = {"deu", "eng", "fra", "ita", "spa", "por", "nld", "pol", "ces", "slk", "hun",
                                  "ron", "bul", "hrv", "srp", "slv", "ell", "tur", "rus", "ukr", "dan", "swe",
                                  "nor", "fin", "ara", "heb", "zho", "jpn", "kor", "hin", "lit", "sqi"};
    QVariantList list;
    for (const char *c : codes) {
        const QString code = QString::fromLatin1(c);
        QLocale::Language language = QLocale::codeToLanguage(code, QLocale::ISO639Part2);
        if (code == u"nor")
            language = QLocale::NorwegianBokmal;
        if (language == QLocale::AnyLanguage || language == QLocale::C)
            continue;
        const QString name = code == u"nor" ? u"Norwegian"_s : QLocale::languageToString(language);
        list << QVariantMap{{u"code"_s, code}, {u"name"_s, name}};
    }
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(u"name"_s).toString().localeAwareCompare(b.toMap().value(u"name"_s).toString()) < 0;
    });
    return list;
}

void MpvItem::resetPicture()
{
    setAspect(u"auto"_s);
    setFill(false);
    setZoom(0);
}

void MpvItem::setVolume(int volume)
{
    volume = qBound(0, volume, 130);
    if (volume == m_volume)
        return;
    m_volume = volume;
    setMpvProperty(QStringLiteral("volume"), QString::number(volume));
    emit volumeChanged();
}

void MpvItem::setMuted(bool muted)
{
    if (muted == m_muted)
        return;
    m_muted = muted;
    setMpvProperty(QStringLiteral("mute"), muted ? QStringLiteral("yes") : QStringLiteral("no"));
    emit volumeChanged();
}
