// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tvplayer.h"

#include "speaker.h"

#include <satip/tsbuffer.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QLocale>
#include <QLoggingCategory>
#include <QStandardPaths>
#include <QStorageInfo>

#include <cstdarg>

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(lcPlayer, "qsatip.player", QtInfoMsg)
Q_LOGGING_CATEGORY(lcFfmpeg, "qsatip.ffmpeg", QtWarningMsg)

namespace {

// Live TV as it comes in.
class BufferSource : public TsSource
{
public:
    explicit BufferSource(std::shared_ptr<satip::TsBuffer> buffer) : m_buffer(std::move(buffer)) {}
    ~BufferSource() override { wake(); }

    int read(uint8_t *data, int size, int timeoutMs) override
    {
        if (m_woken.exchange(false))
            return 0;
        const qsizetype n = m_buffer->read(reinterpret_cast<char *>(data), size);
        if (n > 0)
            return int(n);
        m_buffer->waitForData(timeoutMs);
        return 0;
    }
    void wake() override
    {
        m_woken = true;
        m_buffer->wakeReaders();
    }

private:
    std::shared_ptr<satip::TsBuffer> m_buffer;
    std::atomic<bool> m_woken{false};
};

void logToQt(const char *message)
{
    qCInfo(lcPlayer).noquote() << message;
}

// FFmpeg's errors, as damaged broadcasts give plenty, go to the app's log.
void logFfmpeg(void *object, int level, const char *format, va_list args)
{
    if (level > AV_LOG_ERROR || !lcFfmpeg().isWarningEnabled())
        return;
    char line[1024];
    int prefix = 1;
    av_log_format_line(object, level, format, args, line, sizeof line, &prefix);
    qCWarning(lcFfmpeg).noquote() << QByteArray(line).trimmed();
}

// "deu" -> "German"; DVB uses a few codes outside ISO 639 too.
QString languageName(const QString &code)
{
    if (code.isEmpty())
        return {};
    if (code == u"qaa")
        return TvPlayer::tr("Original language");
    if (code == u"mul")
        return TvPlayer::tr("Several languages");
    const QLocale::Language language = QLocale::codeToLanguage(code, QLocale::AnyLanguageCode);
    return language == QLocale::AnyLanguage ? code : QLocale::languageToString(language);
}

}

TvPlayer::TvPlayer(QObject *parent) : Player(parent)
{
    player::setLogger(logToQt);
    av_log_set_callback(logFfmpeg);
    m_positionTimer.setInterval(500);
    connect(&m_positionTimer, &QTimer::timeout, this, &TvPlayer::refreshPosition);
}

TvPlayer::~TvPlayer()
{
    // Its threads draw into this object.
    m_player.stop();
}

void TvPlayer::begin(std::shared_ptr<TsSource> source, bool live)
{
    setVideoRunning(false);
    m_videoInfo.clear();
    emit videoInfoChanged();
    {
        QMutexLocker lock(&m_frameMutex);
        m_frame = {};
    }
    emit frameReady();
    m_live = live;
    m_position = m_duration = 0;
    emit positionChanged();
    if (m_paused) {
        m_paused = false;
        m_player.setPaused(false);
        emit playStateChanged();
    }
    m_player.play(std::move(source), languages());
    m_positionTimer.start();
}

void TvPlayer::playFile(const QString &path)
{
    auto source = std::make_shared<FileSource>(QFile::encodeName(path).toStdString(), false);
    if (!source->isOpen()) {
        emit playbackError(tr("Cannot open %1").arg(path));
        return;
    }
    begin(source, false);
}

void TvPlayer::playBuffer(std::shared_ptr<satip::TsBuffer> buffer)
{
    std::shared_ptr<TsSource> source = std::make_shared<BufferSource>(std::move(buffer));
    if (m_timeshiftMinutes > 0) {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/timeshift"_s;
        QDir().mkpath(dir);
        // About 12 Mbit/s, an HD channel; never more than half the free space.
        qint64 capacity = qint64(m_timeshiftMinutes) * 60 * 1500 * 1000;
        const qint64 room = QStorageInfo(dir).bytesAvailable() / 2;
        if (room > 0)
            capacity = qMin(capacity, room);
        const QString path = dir + u"/ring-%1.ts"_s.arg(QCoreApplication::applicationPid());
        source = std::make_shared<RingSource>(source, QFile::encodeName(path).toStdString(), capacity);
    }
    begin(source, m_timeshiftMinutes > 0);
}

void TvPlayer::stop()
{
    m_player.stop();
    m_positionTimer.stop();
    setVideoRunning(false);
    {
        QMutexLocker lock(&m_frameMutex);
        m_frame = {};
    }
    emit frameReady();
    m_position = m_duration = 0;
    emit positionChanged();
}

void TvPlayer::setVideoRunning(bool running)
{
    if (running == m_videoRunning)
        return;
    m_videoRunning = running;
    emit videoRunningChanged();
}

std::vector<std::string> TvPlayer::languages() const
{
    QString audio = m_audioLanguage;
    if (audio.isEmpty())
        audio = QLocale::languageToCode(QLocale::system().language(), QLocale::ISO639Part2T);
    std::vector<std::string> list{audio.toStdString()};
    if (audio != u"eng")
        list.push_back("eng");
    return list;
}

void TvPlayer::refreshPosition()
{
    const std::array<double, 4> p = m_player.progress();
    if (p[0] != m_position || p[1] != m_duration) {
        m_position = p[0];
        m_duration = p[1];
        emit positionChanged();
    }
}

void TvPlayer::setPaused(bool paused)
{
    if (paused == m_paused)
        return;
    m_paused = paused;
    m_player.setPaused(paused);
    emit playStateChanged();
}

void TvPlayer::seekBy(double seconds)
{
    seekTo(m_position + seconds);
}

void TvPlayer::seekTo(double seconds)
{
    const double end = m_live ? qMax(0.0, m_duration - 1.0) : m_duration;
    const double target = qBound(0.0, seconds, end);
    m_player.seek(target);
    m_position = target;
    emit positionChanged();
}

void TvPlayer::goLive()
{
    m_player.goLive();
    setPaused(false);
}

QImage TvPlayer::takeFrame()
{
    QMutexLocker lock(&m_frameMutex);
    return std::exchange(m_frame, QImage());
}

QSize TvPlayer::displaySize() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_displaySize;
}

std::unique_ptr<player::Sound> TvPlayer::makeSound()
{
    return std::make_unique<Speaker>(m_audioDevice);
}

void TvPlayer::draw(const AVFrame *frame)
{
    QImage image(frame->width, frame->height, QImage::Format_ARGB32);
    // ARGB32 is BGRA in memory on the machines this runs on.
    if (!m_converter.convert(frame, AV_PIX_FMT_BGRA, image.bits(), int(image.bytesPerLine())))
        return;
    {
        QMutexLocker lock(&m_frameMutex);
        m_frame = std::move(image);
    }
    emit frameReady();
}

void TvPlayer::videoSize(int width, int height)
{
    QMutexLocker lock(&m_frameMutex);
    m_displaySize = QSize(width, height);
}

void TvPlayer::started(const std::string &info)
{
    const QString text = QString::fromStdString(info);
    QMetaObject::invokeMethod(this, [this, text] {
        m_videoInfo = text == u"radio" ? QString() : text;
        emit videoInfoChanged();
        setVideoRunning(true);
    });
}

void TvPlayer::tracks(const std::vector<player::AudioTrack> &tracks, int selected)
{
    QVariantList list;
    for (const player::AudioTrack &t : tracks) {
        QString label = languageName(QString::fromStdString(t.language));
        if (!t.detail.empty())
            label += (label.isEmpty() ? u""_s : u" "_s) + u"(%1)"_s.arg(QString::fromStdString(t.detail));
        if (label.isEmpty())
            label = u"#%1"_s.arg(t.id);
        list << QVariantMap{{u"id"_s, t.id}, {u"label"_s, label}, {u"selected"_s, t.id == selected}};
    }
    QMetaObject::invokeMethod(this, [this, list] {
        if (list == m_audioTracks)
            return;
        m_audioTracks = list;
        emit tracksChanged();
    });
}

void TvPlayer::selectAudio(int id)
{
    m_player.selectAudio(id);
}

void TvPlayer::cycleAudio()
{
    if (m_audioTracks.size() < 2)
        return;
    qsizetype current = 0;
    for (qsizetype i = 0; i < m_audioTracks.size(); ++i) {
        if (m_audioTracks[i].toMap().value(u"selected"_s).toBool())
            current = i;
    }
    selectAudio(m_audioTracks[(current + 1) % m_audioTracks.size()].toMap().value(u"id"_s).toInt());
}

void TvPlayer::applyVolume()
{
    m_player.setVolume(m_muted ? 0.0f : float(m_volume) / 100.0f);
}

void TvPlayer::setVolume(int volume)
{
    volume = qBound(0, volume, 130);
    if (volume == m_volume)
        return;
    m_volume = volume;
    applyVolume();
    emit volumeChanged();
}

void TvPlayer::setMuted(bool muted)
{
    if (muted == m_muted)
        return;
    m_muted = muted;
    applyVolume();
    emit volumeChanged();
}

void TvPlayer::setAspect(const QString &aspect)
{
    static const QStringList known{u"auto"_s, u"16:9"_s, u"4:3"_s, u"21:9"_s, u"stretch"_s};
    const QString value = known.contains(aspect) ? aspect : u"auto"_s;
    if (value == m_aspect)
        return;
    m_aspect = value;
    emit pictureChanged();
}

void TvPlayer::setFill(bool fill)
{
    if (fill == m_fill)
        return;
    m_fill = fill;
    emit pictureChanged();
}

void TvPlayer::setZoom(int zoom)
{
    zoom = qBound(0, zoom, 10);
    if (zoom == m_zoom)
        return;
    m_zoom = zoom;
    emit pictureChanged();
}

void TvPlayer::resetPicture()
{
    setAspect(u"auto"_s);
    setFill(false);
    setZoom(0);
}

void TvPlayer::setDeinterlace(const QString &mode)
{
    const QString value = mode == u"yes" || mode == u"no" ? mode : u"auto"_s;
    if (value == m_deinterlace)
        return;
    m_deinterlace = value;
    emit pictureChanged();
}

void TvPlayer::setHardwareDecoding(bool on)
{
    if (on == m_hardwareDecoding)
        return;
    m_hardwareDecoding = on;
    emit pictureChanged();
}

void TvPlayer::setAudioLanguage(const QString &code)
{
    if (code == m_audioLanguage)
        return;
    m_audioLanguage = code;
    emit languagesChanged();
}

void TvPlayer::setSubtitleLanguage(const QString &code)
{
    if (code == m_subtitleLanguage)
        return;
    m_subtitleLanguage = code;
    emit languagesChanged();
}

void TvPlayer::setAudioDevice(const QString &device)
{
    const QString value = device.isEmpty() ? u"auto"_s : device;
    if (value == m_audioDevice)
        return;
    m_audioDevice = value;
    emit audioDeviceChanged();
}

QVariantList TvPlayer::audioDevices() const
{
    return Speaker::devices();
}

void TvPlayer::setTimeshiftMinutes(int minutes)
{
    minutes = qBound(0, minutes, 240);
    if (minutes == m_timeshiftMinutes)
        return;
    m_timeshiftMinutes = minutes;
    emit timeshiftChanged();
}

QVariantList TvPlayer::languageChoices() const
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
