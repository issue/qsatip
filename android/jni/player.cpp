// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later

// The app's player: FFmpeg reads and decodes the stream, MediaCodec through
// FFmpeg where the phone can and FFmpeg's own decoders where it can't (as on
// damaged data), AAudio plays the sound and keeps the clock, and pictures go
// to the surface of a SurfaceView.

#include "QSatipBridge.h"
#include "TsSource.h"

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <jni.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavcodec/jni.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <sstream>

qsatip::Stream openCurrentStream();

namespace {

JavaVM *javaVm = nullptr;

// How much is queued before the clock starts, against network jitter.
constexpr double Preroll = 0.5;
// A jump in the timestamps larger than this starts the clock over.
constexpr double MaxJump = 3.0;
// A picture this late is dropped.
constexpr double Late = 0.1;
// Pictures queued. In a stream the pictures come well ahead of their sound,
// so while the sound runs low the queue may grow, up to that many seconds.
constexpr size_t MaxPictures = 16;
constexpr double MaxPictureSpan = 2.0;
constexpr double LowSound = 0.3;
constexpr double MaxSound = 1.0;

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "qsatip.player", __VA_ARGS__)

// FFmpeg's messages go to the log only while MediaCodec opens: damaged
// streams make the decoders complain all the time.
thread_local bool logFfmpeg = false;

void ffmpegLog(void *, int level, const char *format, va_list args)
{
    if (logFfmpeg && level <= AV_LOG_WARNING)
        __android_log_vprint(ANDROID_LOG_INFO, "qsatip.player", format, args);
}

double seconds(int64_t ts, AVRational tb)
{
    return ts * av_q2d(tb);
}

double now()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

// The JNIEnv of this thread; a thread Java doesn't know is attached while
// the object lives.
class JavaThread
{
public:
    JavaThread()
    {
        if (javaVm->GetEnv(reinterpret_cast<void **>(&m_env), JNI_VERSION_1_6) != JNI_OK) {
            javaVm->AttachCurrentThread(&m_env, nullptr);
            m_attached = true;
        }
    }
    ~JavaThread()
    {
        if (m_attached)
            javaVm->DetachCurrentThread();
    }
    JNIEnv *env() const { return m_env; }

private:
    JNIEnv *m_env = nullptr;
    bool m_attached = false;
};

// ISO 639-2 has two codes for some languages; DVB uses either.
std::string languageOf(const AVStream *st)
{
    const AVDictionaryEntry *tag = av_dict_get(st->metadata, "language", nullptr, 0);
    // "nar" marks narration, not a language.
    if (!tag || strlen(tag->value) != 3 || strcasecmp(tag->value, "nar") == 0)
        return {};
    std::string code = tag->value;
    for (char &c : code)
        c = char(tolower(c));
    static const char *const pairs[][2] = {
        {"ger", "deu"}, {"fre", "fra"}, {"dut", "nld"}, {"cze", "ces"}, {"gre", "ell"}, {"chi", "zho"},
        {"per", "fas"}, {"rum", "ron"}, {"slo", "slk"}, {"alb", "sqi"}, {"arm", "hye"}, {"baq", "eus"},
        {"bur", "mya"}, {"geo", "kat"}, {"ice", "isl"}, {"mac", "mkd"}, {"mao", "mri"}, {"may", "msa"},
        {"wel", "cym"}, {"tib", "bod"},
    };
    for (const auto &pair : pairs) {
        if (code == pair[0])
            return pair[1];
    }
    return code;
}

// An audio description for the blind, rather than the programme's sound.
bool describes(const AVStream *st)
{
    if (st->disposition & AV_DISPOSITION_VISUAL_IMPAIRED)
        return true;
    const AVDictionaryEntry *tag = av_dict_get(st->metadata, "language", nullptr, 0);
    return tag && strcasecmp(tag->value, "nar") == 0;
}

std::string codecName(const AVStream *st)
{
    std::string name;
    switch (st->codecpar->codec_id) {
    case AV_CODEC_ID_AC3:
        name = "Dolby Digital";
        break;
    case AV_CODEC_ID_EAC3:
        name = "Dolby Digital Plus";
        break;
    case AV_CODEC_ID_AAC:
    case AV_CODEC_ID_AAC_LATM:
        name = "AAC";
        break;
    case AV_CODEC_ID_MP2:
    case AV_CODEC_ID_MP3:
        name = "MPEG";
        break;
    default:
        return {};
    }
    if (st->codecpar->ch_layout.nb_channels >= 6)
        name += " 5.1";
    return name;
}

std::string videoInfo(const AVCodecContext *ctx, const AVFrame *frame)
{
    const char *codec;
    switch (ctx->codec_id) {
    case AV_CODEC_ID_MPEG2VIDEO:
        codec = "MPEG-2";
        break;
    case AV_CODEC_ID_H264:
        codec = "H.264";
        break;
    case AV_CODEC_ID_HEVC:
        codec = "HEVC";
        break;
    default:
        codec = avcodec_get_name(ctx->codec_id);
    }
    std::string info = std::to_string(frame->width) + "\u00d7" + std::to_string(frame->height) + " " + codec;
    if (frame->color_trc == AVCOL_TRC_SMPTE2084)
        info += " HDR10";
    else if (frame->color_trc == AVCOL_TRC_ARIB_STD_B67)
        info += " HLG";
    return info;
}

// Stereo float played by AAudio. Knows which stream time is heard, which is
// the clock while there is sound.
class Sound
{
public:
    ~Sound() { close(); }

    bool open(int rate)
    {
        close();
        AAudioStreamBuilder *builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK)
            return false;
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setSampleRate(builder, rate);
        AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_MEDIA);
        AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_MOVIE);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_POWER_SAVING);
        AAudioStreamBuilder_setDataCallback(builder, callback, this);
        const bool ok = AAudioStreamBuilder_openStream(builder, &m_stream) == AAUDIO_OK;
        AAudioStreamBuilder_delete(builder);
        if (!ok) {
            m_stream = nullptr;
            return false;
        }
        m_rate = AAudioStream_getSampleRate(m_stream);
        return true;
    }

    void close()
    {
        if (m_stream) {
            AAudioStream_requestStop(m_stream);
            AAudioStream_close(m_stream);
            m_stream = nullptr;
        }
        flush();
    }

    bool isOpen() const { return m_stream; }
    int rate() const { return m_rate; }

    void start()
    {
        if (m_stream)
            AAudioStream_requestStart(m_stream);
    }

    void pause()
    {
        if (m_stream)
            AAudioStream_requestPause(m_stream);
    }

    void flush()
    {
        std::lock_guard lock(m_mutex);
        m_chunks.clear();
        m_marks.clear();
        m_queued = 0;
    }

    void write(std::vector<float> samples, double at)
    {
        std::lock_guard lock(m_mutex);
        m_queued += samples.size() / 2;
        m_chunks.push_back({std::move(samples), 0, at});
    }

    // Seconds queued and not yet played.
    double queued() const
    {
        std::lock_guard lock(m_mutex);
        return m_rate ? double(m_queued) / m_rate : 0;
    }

    // The stream time heard now; NAN when unknown.
    double clock() const
    {
        if (!m_stream)
            return NAN;
        int64_t frame = 0;
        int64_t ns = 0;
        if (AAudioStream_getTimestamp(m_stream, CLOCK_MONOTONIC, &frame, &ns) != AAUDIO_OK)
            return NAN;
        std::lock_guard lock(m_mutex);
        // The last stretch of real sound that began at or before that frame.
        const Mark *mark = nullptr;
        for (const Mark &m : m_marks) {
            if (m.frame > frame)
                break;
            mark = &m;
        }
        if (!mark)
            return NAN;
        const int64_t into = std::min(frame - mark->frame, mark->frames);
        double at = mark->at + double(into) / m_rate;
        // Between timestamps the sound goes on, unless it ran out.
        if (frame - mark->frame < mark->frames && AAudioStream_getState(m_stream) == AAUDIO_STREAM_STATE_STARTED)
            at += std::max(0.0, now() - ns / 1e9);
        return at;
    }

private:
    struct Chunk
    {
        std::vector<float> samples;
        size_t used;
        double at;
    };
    // Device frame `frame` and the `frames` after it played sound from `at` on.
    struct Mark
    {
        int64_t frame;
        int64_t frames;
        double at;
    };

    static aaudio_data_callback_result_t callback(AAudioStream *, void *user, void *data, int32_t frames)
    {
        static_cast<Sound *>(user)->fill(static_cast<float *>(data), frames);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    void fill(float *out, int32_t frames)
    {
        std::lock_guard lock(m_mutex);
        int32_t done = 0;
        while (done < frames && !m_chunks.empty()) {
            Chunk &c = m_chunks.front();
            const size_t left = (c.samples.size() - c.used) / 2;
            const int32_t n = int32_t(std::min<size_t>(left, size_t(frames - done)));
            const double at = c.at + double(c.used / 2) / m_rate;
            if (!m_marks.empty() && m_marks.back().frame + m_marks.back().frames == m_played + done
                && std::fabs(m_marks.back().at + double(m_marks.back().frames) / m_rate - at) < 0.002)
                m_marks.back().frames += n;
            else
                m_marks.push_back({m_played + done, n, at});
            memcpy(out + done * 2, c.samples.data() + c.used, size_t(n) * 2 * sizeof(float));
            c.used += size_t(n) * 2;
            done += n;
            m_queued -= n;
            if (c.used >= c.samples.size())
                m_chunks.pop_front();
        }
        if (done < frames)
            memset(out + done * 2, 0, size_t(frames - done) * 2 * sizeof(float));
        m_played += frames;
        while (m_marks.size() > 64)
            m_marks.pop_front();
    }

    AAudioStream *m_stream = nullptr;
    int m_rate = 0;
    mutable std::mutex m_mutex;
    std::deque<Chunk> m_chunks;
    std::deque<Mark> m_marks;
    int64_t m_queued = 0;
    int64_t m_played = 0;
};

class Player;

// One stream from start to stop: read and decoded on one thread, shown on
// another.
class Session
{
public:
    Session(Player *player, std::shared_ptr<TsSource> source, std::vector<std::string> languages, bool paused);
    ~Session();

    void setPaused(bool paused);
    void selectAudio(int index) { m_wantAudio = index; }

    TsSource &source() const { return *m_input; }
    // Done on the session's thread, before the next packet.
    void seekTo(int64_t offset)
    {
        m_seekOffset = offset;
        m_input->wake();
        m_changed.notify_all();
    }
    // The end of a file was reached.
    bool ended() const { return m_ended; }
    // From the stream: the first timestamp and the length, in seconds; NAN
    // when unknown.
    double startTime() const { return m_startTime; }
    double duration() const { return m_duration; }
    // What plays now: its timestamp, and the byte offset it came from.
    double playingTime() const
    {
        std::lock_guard lock(m_mutex);
        return clock();
    }
    int64_t playingOffset() const;

private:
    void run();
    bool open();
    void close();
    AVCodecContext *openVideo(int index, bool hardware);
    AVCodecContext *openCodec(int index);
    int pickAudio() const;
    void switchAudio(int index);
    void reportTracks();
    void decodeVideo(const AVPacket *packet);
    void receiveVideo();
    bool toSoftware();
    void decodeAudio(const AVPacket *packet);
    void videoFrame(AVFrame *frame);
    bool setUpDeinterlacer(const AVFrame *frame, AVRational tb);
    void queuePicture(const AVFrame *frame, AVRational tb);
    void playAudio(const AVFrame *frame);
    void queued(double at);
    void startClock();
    void startOver();
    double clock() const;
    void show();
    void draw(const AVFrame *frame);

    static int readPacket(void *opaque, uint8_t *data, int size);
    static int64_t seekPacket(void *opaque, int64_t offset, int whence);
    static int interrupted(void *opaque);
    void seekBytes(int64_t offset);
    void notePosition(const AVPacket *packet);

    Player *m_player;
    std::shared_ptr<TsSource> m_input;
    std::vector<std::string> m_languages;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_paused;
    std::atomic<int> m_wantAudio{-1};
    std::atomic<int64_t> m_seekOffset{-1};
    std::atomic<bool> m_ended{false};
    std::atomic<double> m_startTime{NAN};
    std::atomic<double> m_duration{NAN};
    struct Position
    {
        double time;
        int64_t offset;
    };
    mutable std::mutex m_positionMutex;
    std::deque<Position> m_positions;

    AVFormatContext *m_format = nullptr;
    AVCodecContext *m_videoCtx = nullptr;
    AVCodecContext *m_audioCtx = nullptr;
    int m_videoIndex = -1;
    int m_audioIndex = -1;
    bool m_hardware = false;

    AVFilterGraph *m_graph = nullptr;
    AVFilterContext *m_source = nullptr;
    AVFilterContext *m_sink = nullptr;
    int m_graphWidth = 0;
    int m_graphHeight = 0;
    int m_graphFormat = -1;
    AVFrame *m_filtered = av_frame_alloc();

    SwrContext *m_swr = nullptr;
    AVChannelLayout m_swrLayout{};
    int m_swrFormat = -1;
    int m_swrRate = 0;
    Sound m_sound;

    // Decoded pictures with their stream time, for the drawing thread.
    struct Picture
    {
        AVFrame *frame;
        double at;
    };
    mutable std::mutex m_mutex;
    std::condition_variable m_changed;
    std::deque<Picture> m_pictures;

    // The clock, in stream seconds. Without sound it runs on the system clock.
    std::atomic<bool> m_clockStarted{false};
    double m_start = NAN;
    double m_last = NAN;
    double m_firstAudio = NAN;
    double m_systemStart = 0;
    double m_pausedAt = NAN;
    // Paused sound gives no timestamps: the clock holds where it stopped.
    double m_heldAt = NAN;
    std::atomic<bool> m_reported{false};

    SwsContext *m_sws = nullptr;
    int m_videoWidth = 0;
    int m_videoHeight = 0;

    std::thread m_thread;
    std::thread m_shower;
};

// What Kotlin holds: the surface, the listener, and the session that plays.
class Player
{
public:
    Player(JNIEnv *env, jobject listener)
    {
        m_listener = env->NewGlobalRef(listener);
        jclass cls = env->GetObjectClass(listener);
        m_onVideoSize = env->GetMethodID(cls, "onVideoSize", "(II)V");
        m_onStarted = env->GetMethodID(cls, "onStarted", "(Ljava/lang/String;)V");
        m_onEnded = env->GetMethodID(cls, "onEnded", "()V");
        m_onTracks = env->GetMethodID(cls, "onAudioTracks", "([I[Ljava/lang/String;[Ljava/lang/String;I)V");
    }

    ~Player()
    {
        stop();
        setWindow(nullptr);
        JavaThread thread;
        thread.env()->DeleteGlobalRef(m_listener);
    }

    void play(std::shared_ptr<TsSource> source, std::vector<std::string> languages)
    {
        stop();
        m_session = std::make_unique<Session>(this, std::move(source), std::move(languages), m_paused);
    }

    void stop() { m_session.reset(); }

    // Position, length, at the live edge, ended: on a timeline in seconds, a
    // file from its start, timeshift from the oldest second kept.
    std::array<double, 4> progress() const
    {
        const Session *s = m_session.get();
        if (!s)
            return {0, 0, 0, 0};
        double position = 0;
        double duration = 0;
        bool live = false;
        const bool ended = s->ended();
        if (auto *ring = dynamic_cast<RingSource *>(&s->source())) {
            const double oldest = ring->oldestTime();
            const double newest = ring->newestTime();
            const int64_t offset = s->playingOffset();
            const double at = offset >= 0 ? ring->timeOf(offset) : newest;
            duration = std::max(0.0, newest - oldest);
            position = std::clamp(at - oldest, 0.0, duration);
            live = newest - at < 4;
        } else if (s->source().canSeek()) {
            const double start = s->startTime();
            const double clock = s->playingTime();
            position = !std::isnan(clock) && !std::isnan(start) ? std::max(0.0, clock - start) : 0;
            duration = std::isnan(s->duration()) ? 0 : s->duration();
            // A recording that runs grows past the length found at the start.
            const int64_t offset = s->playingOffset();
            const int64_t size = s->source().size();
            if (s->source().growing() && offset > 0 && size > 0 && position > 10)
                duration = std::max(duration, position * double(size) / double(offset));
            if (ended)
                position = duration;
        }
        m_duration = duration;
        return {position, duration, live ? 1.0 : 0.0, ended ? 1.0 : 0.0};
    }

    void seek(double position)
    {
        Session *s = m_session.get();
        if (!s || !s->source().canSeek())
            return;
        int64_t offset;
        if (auto *ring = dynamic_cast<RingSource *>(&s->source())) {
            offset = ring->offsetAt(ring->oldestTime() + std::max(0.0, position));
        } else {
            const int64_t size = s->source().size();
            if (m_duration <= 0 || size <= 0)
                return;
            offset = int64_t(std::clamp(position / m_duration, 0.0, 1.0) * double(size));
            offset -= offset % 188;
        }
        s->seekTo(offset);
    }

    // Timeshift: back to the live edge.
    void goLive()
    {
        Session *s = m_session.get();
        if (s && dynamic_cast<RingSource *>(&s->source()))
            s->seekTo(s->source().size());
    }

    void setPaused(bool paused)
    {
        m_paused = paused;
        if (m_session)
            m_session->setPaused(paused);
    }

    void selectAudio(int index)
    {
        if (m_session)
            m_session->selectAudio(index);
    }

    void setWindow(ANativeWindow *window)
    {
        std::lock_guard lock(m_windowMutex);
        if (m_window)
            ANativeWindow_release(m_window);
        m_window = window;
        m_windowWidth = 0;
        m_windowHeight = 0;
    }

    // Draws on the surface, when there is one. Called on the drawing thread.
    template<typename Fill>
    void draw(int width, int height, Fill fill)
    {
        std::lock_guard lock(m_windowMutex);
        if (!m_window)
            return;
        if (width != m_windowWidth || height != m_windowHeight) {
            ANativeWindow_setBuffersGeometry(m_window, width, height, AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM);
            m_windowWidth = width;
            m_windowHeight = height;
        }
        ANativeWindow_Buffer buffer;
        if (ANativeWindow_lock(m_window, &buffer, nullptr) != 0)
            return;
        fill(static_cast<uint8_t *>(buffer.bits), buffer.stride * 4);
        ANativeWindow_unlockAndPost(m_window);
    }

    void videoSize(JNIEnv *env, int width, int height) { env->CallVoidMethod(m_listener, m_onVideoSize, width, height); }

    void started(JNIEnv *env, const std::string &info)
    {
        jstring text = env->NewStringUTF(info.c_str());
        env->CallVoidMethod(m_listener, m_onStarted, text);
        env->DeleteLocalRef(text);
    }

    void ended(JNIEnv *env) { env->CallVoidMethod(m_listener, m_onEnded); }

    void tracks(JNIEnv *env, const std::vector<int> &ids, const std::vector<std::string> &languages,
                const std::vector<std::string> &details, int selected)
    {
        const jsize n = jsize(ids.size());
        jintArray idArray = env->NewIntArray(n);
        env->SetIntArrayRegion(idArray, 0, n, ids.data());
        jclass stringClass = env->FindClass("java/lang/String");
        jobjectArray languageArray = env->NewObjectArray(n, stringClass, nullptr);
        jobjectArray detailArray = env->NewObjectArray(n, stringClass, nullptr);
        for (jsize i = 0; i < n; ++i) {
            jstring l = env->NewStringUTF(languages[size_t(i)].c_str());
            jstring d = env->NewStringUTF(details[size_t(i)].c_str());
            env->SetObjectArrayElement(languageArray, i, l);
            env->SetObjectArrayElement(detailArray, i, d);
            env->DeleteLocalRef(l);
            env->DeleteLocalRef(d);
        }
        env->CallVoidMethod(m_listener, m_onTracks, idArray, languageArray, detailArray, selected);
        env->DeleteLocalRef(idArray);
        env->DeleteLocalRef(languageArray);
        env->DeleteLocalRef(detailArray);
        env->DeleteLocalRef(stringClass);
    }

private:
    jobject m_listener;
    jmethodID m_onVideoSize;
    jmethodID m_onStarted;
    jmethodID m_onEnded;
    jmethodID m_onTracks;
    std::unique_ptr<Session> m_session;
    bool m_paused = false;
    mutable double m_duration = 0;
    std::mutex m_windowMutex;
    ANativeWindow *m_window = nullptr;
    int m_windowWidth = 0;
    int m_windowHeight = 0;
};

Session::Session(Player *player, std::shared_ptr<TsSource> source, std::vector<std::string> languages, bool paused)
    : m_player(player), m_input(std::move(source)), m_languages(std::move(languages)), m_paused(paused)
{
    m_thread = std::thread([this] { run(); });
    m_shower = std::thread([this] { show(); });
}

Session::~Session()
{
    m_stop = true;
    m_input->wake();
    m_changed.notify_all();
    m_thread.join();
    m_shower.join();
}

void Session::setPaused(bool paused)
{
    std::lock_guard lock(m_mutex);
    if (paused == m_paused)
        return;
    m_paused = paused;
    if (!m_clockStarted)
        return;
    if (paused)
        m_heldAt = clock();
    if (m_sound.isOpen()) {
        if (paused)
            m_sound.pause();
        else
            m_sound.start();
    }
    // The system clock stands still while paused, and goes on from where
    // the clock held.
    if (paused) {
        m_pausedAt = now();
    } else if (!std::isnan(m_heldAt)) {
        m_start = m_heldAt;
        m_systemStart = now();
        m_pausedAt = NAN;
        m_heldAt = NAN;
    } else if (!std::isnan(m_pausedAt)) {
        m_systemStart += now() - m_pausedAt;
        m_pausedAt = NAN;
    }
    m_changed.notify_all();
}

int Session::readPacket(void *opaque, uint8_t *data, int size)
{
    auto *s = static_cast<Session *>(opaque);
    // A seek waits for no data: it is done before the next packet.
    while (!s->m_stop && s->m_seekOffset < 0) {
        const int n = s->m_input->read(data, size, 100);
        if (n > 0)
            return n;
        if (n < 0)
            break;
    }
    return AVERROR_EOF;
}

int64_t Session::seekPacket(void *opaque, int64_t offset, int whence)
{
    TsSource &source = *static_cast<Session *>(opaque)->m_input;
    const int64_t size = source.size();
    switch (whence & ~AVSEEK_FORCE) {
    case AVSEEK_SIZE:
        return size;
    case SEEK_SET:
        break;
    case SEEK_CUR:
        offset += source.position();
        break;
    case SEEK_END:
        if (size < 0)
            return -1;
        offset += size;
        break;
    default:
        return -1;
    }
    return source.seek(offset) ? source.position() : -1;
}

void Session::seekBytes(int64_t offset)
{
    // The I/O stopped at the request; it can go on now.
    if (avformat_seek_file(m_format, -1, INT64_MIN, offset, INT64_MAX, AVSEEK_FLAG_BYTE) < 0) {
        avio_seek(m_format->pb, offset, SEEK_SET);
        avformat_flush(m_format);
    }
    m_format->pb->eof_reached = 0;
    m_format->pb->error = 0;
    m_ended = false;
    if (m_videoCtx)
        avcodec_flush_buffers(m_videoCtx);
    if (m_audioCtx)
        avcodec_flush_buffers(m_audioCtx);
    avfilter_graph_free(&m_graph);
    {
        std::lock_guard lock(m_mutex);
        startOver();
    }
    std::lock_guard lock(m_positionMutex);
    m_positions.clear();
}

void Session::notePosition(const AVPacket *packet)
{
    if (packet->pts == AV_NOPTS_VALUE || packet->pos < 0)
        return;
    const double time = seconds(packet->pts, m_format->streams[packet->stream_index]->time_base);
    std::lock_guard lock(m_positionMutex);
    if (!m_positions.empty() && time - m_positions.back().time < 0.2 && time >= m_positions.back().time)
        return;
    m_positions.push_back({time, packet->pos});
    while (m_positions.size() > 600)
        m_positions.pop_front();
}

int64_t Session::playingOffset() const
{
    const double now = playingTime();
    std::lock_guard lock(m_positionMutex);
    if (m_positions.empty())
        return -1;
    if (std::isnan(now))
        return m_positions.front().offset;
    int64_t offset = m_positions.front().offset;
    for (const Position &p : m_positions) {
        if (p.time > now)
            break;
        offset = p.offset;
    }
    return offset;
}

int Session::interrupted(void *opaque)
{
    return static_cast<Session *>(opaque)->m_stop ? 1 : 0;
}

void Session::run()
{
    JavaThread java;
    if (open()) {
        AVPacket *packet = av_packet_alloc();
        for (;;) {
            const int64_t seekTo = m_seekOffset.exchange(-1);
            if (seekTo >= 0)
                seekBytes(seekTo);
            if (m_stop)
                break;
            if (av_read_frame(m_format, packet) < 0) {
                if (m_seekOffset >= 0)
                    continue;
                if (m_stop)
                    break;
                m_ended = true;
                m_player->ended(java.env());
                if (!m_input->canSeek())
                    break;
                // At the end of a file: it can still go back.
                while (!m_stop && m_seekOffset < 0)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            const int want = m_wantAudio.exchange(-1);
            if (want >= 0 && want != m_audioIndex)
                switchAudio(want);
            if (packet->stream_index == (m_videoIndex >= 0 ? m_videoIndex : m_audioIndex))
                notePosition(packet);
            if (packet->stream_index == m_videoIndex)
                decodeVideo(packet);
            else if (packet->stream_index == m_audioIndex)
                decodeAudio(packet);
            av_packet_unref(packet);
        }
        av_packet_free(&packet);
    }
    close();
}

bool Session::open()
{
    constexpr int ioSize = 64 * 1024;
    auto *ioBuffer = static_cast<unsigned char *>(av_malloc(ioSize));
    AVIOContext *io = avio_alloc_context(ioBuffer, ioSize, 0, this, readPacket, nullptr,
                                         m_input->canSeek() ? seekPacket : nullptr);
    m_format = avformat_alloc_context();
    m_format->pb = io;
    m_format->flags |= AVFMT_FLAG_CUSTOM_IO;
    m_format->interrupt_callback = {interrupted, this};

    AVDictionary *options = nullptr;
    av_dict_set(&options, "analyzeduration", "1500000", 0);
    // The timeshift ring has no end to find a length at.
    if (dynamic_cast<RingSource *>(m_input.get()))
        av_dict_set(&options, "skip_estimate_duration_from_pts", "1", 0);
    if (avformat_open_input(&m_format, nullptr, av_find_input_format("mpegts"), &options) < 0) {
        av_dict_free(&options);
        // avformat_open_input frees the context on failure, not the I/O.
        av_freep(&io->buffer);
        avio_context_free(&io);
        return false;
    }
    av_dict_free(&options);
    if (avformat_find_stream_info(m_format, nullptr) < 0)
        return false;
    if (m_format->start_time != AV_NOPTS_VALUE)
        m_startTime = double(m_format->start_time) / AV_TIME_BASE;
    if (m_format->duration > 0)
        m_duration = double(m_format->duration) / AV_TIME_BASE;

    m_videoIndex = av_find_best_stream(m_format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    m_audioIndex = pickAudio();
    if (m_videoIndex >= 0) {
        m_videoCtx = openVideo(m_videoIndex, true);
        m_hardware = m_videoCtx;
        if (!m_videoCtx)
            m_videoCtx = openVideo(m_videoIndex, false);
    }
    m_audioCtx = openCodec(m_audioIndex);
    if (!m_videoCtx)
        m_videoIndex = -1;
    if (!m_audioCtx)
        m_audioIndex = -1;
    LOG("playing stream %d (video) and %d (sound)", m_videoIndex, m_audioIndex);
    reportTracks();
    return m_videoCtx || m_audioCtx;
}

void Session::close()
{
    avcodec_free_context(&m_videoCtx);
    avcodec_free_context(&m_audioCtx);
    avfilter_graph_free(&m_graph);
    av_frame_free(&m_filtered);
    swr_free(&m_swr);
    av_channel_layout_uninit(&m_swrLayout);
    m_sound.close();
    if (m_format) {
        AVIOContext *io = m_format->pb;
        avformat_close_input(&m_format);
        if (io) {
            av_freep(&io->buffer);
            avio_context_free(&io);
        }
    }
    std::lock_guard lock(m_mutex);
    for (Picture &p : m_pictures)
        av_frame_free(&p.frame);
    m_pictures.clear();
}

// MediaCodec through FFmpeg, giving pictures back in memory; or FFmpeg's
// own decoder.
AVCodecContext *Session::openVideo(int index, bool hardware)
{
    const AVStream *st = m_format->streams[index];
    const AVCodec *codec = nullptr;
    if (hardware) {
        switch (st->codecpar->codec_id) {
        case AV_CODEC_ID_H264:
            codec = avcodec_find_decoder_by_name("h264_mediacodec");
            break;
        case AV_CODEC_ID_HEVC:
            codec = avcodec_find_decoder_by_name("hevc_mediacodec");
            break;
        case AV_CODEC_ID_MPEG2VIDEO:
            codec = avcodec_find_decoder_by_name("mpeg2_mediacodec");
            break;
        default:
            break;
        }
    } else {
        codec = avcodec_find_decoder(st->codecpar->codec_id);
    }
    if (!codec)
        return nullptr;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(ctx, st->codecpar);
    ctx->pkt_timebase = st->time_base;
    if (!hardware) {
        ctx->thread_count = 0;
        ctx->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
    }
    logFfmpeg = hardware;
    const int ret = avcodec_open2(ctx, codec, nullptr);
    logFfmpeg = false;
    LOG("video decoder %s, %dx%d, %d bytes of extradata: %s", codec->name, st->codecpar->width,
        st->codecpar->height, st->codecpar->extradata_size, ret < 0 ? av_err2str(ret) : "open");
    if (ret < 0)
        avcodec_free_context(&ctx);
    return ctx;
}

AVCodecContext *Session::openCodec(int index)
{
    if (index < 0)
        return nullptr;
    const AVStream *st = m_format->streams[index];
    const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec)
        return nullptr;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(ctx, st->codecpar);
    ctx->pkt_timebase = st->time_base;
    if (avcodec_open2(ctx, codec, nullptr) < 0)
        avcodec_free_context(&ctx);
    return ctx;
}

// The first track in a wanted language, audio description last.
int Session::pickAudio() const
{
    const int best = av_find_best_stream(m_format, AVMEDIA_TYPE_AUDIO, -1, m_videoIndex, nullptr, 0);
    for (const std::string &wanted : m_languages) {
        int found = -1;
        for (unsigned i = 0; i < m_format->nb_streams; ++i) {
            const AVStream *st = m_format->streams[i];
            if (st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || !avcodec_find_decoder(st->codecpar->codec_id))
                continue;
            if (languageOf(st) != wanted)
                continue;
            if (!describes(st))
                return int(i);
            if (found < 0)
                found = int(i);
        }
        if (found >= 0)
            return found;
    }
    return best;
}

void Session::switchAudio(int index)
{
    if (index < 0 || unsigned(index) >= m_format->nb_streams
        || m_format->streams[index]->codecpar->codec_type != AVMEDIA_TYPE_AUDIO)
        return;
    AVCodecContext *ctx = openCodec(index);
    if (!ctx)
        return;
    avcodec_free_context(&m_audioCtx);
    m_audioCtx = ctx;
    m_audioIndex = index;
    m_sound.flush();
    reportTracks();
}

// Language and a description like "Dolby Digital 5.1 · Audio description",
// for Kotlin to name in the phone's language.
void Session::reportTracks()
{
    std::vector<int> ids;
    std::vector<std::string> languages;
    std::vector<std::string> details;
    for (unsigned i = 0; i < m_format->nb_streams; ++i) {
        const AVStream *st = m_format->streams[i];
        if (st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || !avcodec_find_decoder(st->codecpar->codec_id))
            continue;
        std::string detail = describes(st) ? "Audio description" : "";
        const std::string codec = codecName(st);
        if (!codec.empty())
            detail += (detail.empty() ? "" : " \u00b7 ") + codec;
        ids.push_back(int(i));
        languages.push_back(languageOf(st));
        details.push_back(detail);
    }
    JavaThread java;
    m_player->tracks(java.env(), ids, languages, details, m_audioIndex);
}

void Session::decodeVideo(const AVPacket *packet)
{
    // MediaCodec takes no more while its output is full.
    for (int tries = 0; !m_stop && tries < 100; ++tries) {
        const int sent = avcodec_send_packet(m_videoCtx, packet);
        if (sent < 0 && sent != AVERROR(EAGAIN)) {
            if (m_hardware)
                LOG("MediaCodec took no data: %s", av_err2str(sent));
            if (m_hardware && toSoftware())
                continue;
            return;
        }
        receiveVideo();
        if (sent != AVERROR(EAGAIN))
            return;
    }
}

void Session::receiveVideo()
{
    AVFrame *frame = av_frame_alloc();
    while (!m_stop) {
        const int ret = avcodec_receive_frame(m_videoCtx, frame);
        if (ret < 0) {
            if (ret != AVERROR(EAGAIN) && ret != AVERROR_EOF && m_hardware) {
                LOG("MediaCodec failed: %s", av_err2str(ret));
                toSoftware();
            }
            break;
        }
        videoFrame(frame);
        av_frame_unref(frame);
    }
    av_frame_free(&frame);
}

// MediaCodec gave up, as some do on damaged data: FFmpeg's decoder takes over
// for the rest of the session.
bool Session::toSoftware()
{
    AVCodecContext *ctx = openVideo(m_videoIndex, false);
    if (!ctx)
        return false;
    avcodec_free_context(&m_videoCtx);
    m_videoCtx = ctx;
    m_hardware = false;
    avfilter_graph_free(&m_graph);
    return true;
}

void Session::decodeAudio(const AVPacket *packet)
{
    if (avcodec_send_packet(m_audioCtx, packet) < 0)
        return;
    AVFrame *frame = av_frame_alloc();
    while (!m_stop && avcodec_receive_frame(m_audioCtx, frame) >= 0) {
        playAudio(frame);
        av_frame_unref(frame);
    }
    av_frame_free(&frame);
}

void Session::videoFrame(AVFrame *frame)
{
    frame->pts = frame->best_effort_timestamp;
    if (frame->pts == AV_NOPTS_VALUE)
        return;
    const AVRational tb = m_format->streams[m_videoIndex]->time_base;
    if (!(frame->flags & AV_FRAME_FLAG_INTERLACED) || !setUpDeinterlacer(frame, tb)) {
        queuePicture(frame, tb);
        return;
    }
    // Interlaced (most SD, and 1080i): bwdif, one picture per field.
    if (av_buffersrc_add_frame_flags(m_source, frame, AV_BUFFERSRC_FLAG_KEEP_REF) >= 0) {
        const AVRational outTb = av_buffersink_get_time_base(m_sink);
        while (!m_stop && av_buffersink_get_frame(m_sink, m_filtered) >= 0) {
            if (m_filtered->pts != AV_NOPTS_VALUE)
                queuePicture(m_filtered, outTb);
            av_frame_unref(m_filtered);
        }
    }
}

bool Session::setUpDeinterlacer(const AVFrame *frame, AVRational tb)
{
    if (m_graph && m_graphWidth == frame->width && m_graphHeight == frame->height && m_graphFormat == frame->format)
        return true;
    avfilter_graph_free(&m_graph);
    m_graph = avfilter_graph_alloc();
    char args[256];
    snprintf(args, sizeof args, "video_size=%dx%d:pix_fmt=%d:time_base=%d/%d:pixel_aspect=%d/%d", frame->width,
             frame->height, frame->format, tb.num, tb.den, std::max(frame->sample_aspect_ratio.num, 1),
             std::max(frame->sample_aspect_ratio.den, 1));
    AVFilterContext *bwdif = nullptr;
    const bool ok = avfilter_graph_create_filter(&m_source, avfilter_get_by_name("buffer"), "in", args, nullptr, m_graph) >= 0
        && avfilter_graph_create_filter(&bwdif, avfilter_get_by_name("bwdif"), "bwdif", "mode=send_field:deint=interlaced",
                                        nullptr, m_graph) >= 0
        && avfilter_graph_create_filter(&m_sink, avfilter_get_by_name("buffersink"), "out", nullptr, nullptr, m_graph) >= 0
        && avfilter_link(m_source, 0, bwdif, 0) >= 0 && avfilter_link(bwdif, 0, m_sink, 0) >= 0
        && avfilter_graph_config(m_graph, nullptr) >= 0;
    if (!ok) {
        avfilter_graph_free(&m_graph);
        return false;
    }
    m_graphWidth = frame->width;
    m_graphHeight = frame->height;
    m_graphFormat = frame->format;
    return true;
}

// Waits while enough pictures are queued, then hands this one to the
// drawing thread.
void Session::queuePicture(const AVFrame *frame, AVRational tb)
{
    const double at = seconds(frame->pts, tb);
    std::unique_lock lock(m_mutex);
    auto full = [this] {
        const size_t n = m_pictures.size();
        if (n < MaxPictures)
            return false;
        return m_audioIndex < 0 || m_sound.queued() > LowSound
            || m_pictures.back().at - m_pictures.front().at >= MaxPictureSpan;
    };
    while (!m_stop && m_seekOffset < 0 && full()) {
        // A stopped clock lets only so much in: that is the preroll then.
        if (!m_clockStarted) {
            if (std::isnan(m_start))
                m_start = m_pictures.front().at;
            startClock();
        }
        m_changed.wait_for(lock, std::chrono::milliseconds(20));
    }
    if (m_stop || m_seekOffset >= 0)
        return;
    queued(at);
    AVFrame *copy = av_frame_clone(frame);
    if (!copy)
        return;
    m_pictures.push_back({copy, at});
    m_changed.notify_all();
}

void Session::playAudio(const AVFrame *frame)
{
    const int64_t ts = frame->best_effort_timestamp;
    if (ts == AV_NOPTS_VALUE || frame->nb_samples <= 0)
        return;
    if (!m_swr || m_swrFormat != frame->format || m_swrRate != frame->sample_rate
        || av_channel_layout_compare(&m_swrLayout, &frame->ch_layout) != 0) {
        swr_free(&m_swr);
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&m_swr, &stereo, AV_SAMPLE_FMT_FLT, frame->sample_rate, &frame->ch_layout,
                                AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr) < 0
            || swr_init(m_swr) < 0) {
            swr_free(&m_swr);
            return;
        }
        av_channel_layout_uninit(&m_swrLayout);
        av_channel_layout_copy(&m_swrLayout, &frame->ch_layout);
        m_swrFormat = frame->format;
        if (m_swrRate != frame->sample_rate || !m_sound.isOpen()) {
            m_swrRate = frame->sample_rate;
            // A new sound output: the clock starts over with it.
            std::lock_guard lock(m_mutex);
            const bool started = m_clockStarted;
            if (!m_sound.open(m_swrRate))
                return;
            if (started && !m_paused)
                m_sound.start();
        }
    }
    if (!m_sound.isOpen())
        return;
    const int capacity = swr_get_out_samples(m_swr, frame->nb_samples);
    std::vector<float> samples(size_t(capacity) * 2);
    uint8_t *out[1] = {reinterpret_cast<uint8_t *>(samples.data())};
    const int n = swr_convert(m_swr, out, capacity, frame->extended_data, frame->nb_samples);
    if (n <= 0)
        return;
    samples.resize(size_t(n) * 2);
    const double at = seconds(ts, m_format->streams[m_audioIndex]->time_base);

    std::unique_lock lock(m_mutex);
    while (!m_stop && m_seekOffset < 0 && m_sound.queued() > MaxSound) {
        if (!m_clockStarted) {
            if (std::isnan(m_start))
                m_start = m_firstAudio;
            if (!std::isnan(m_start))
                startClock();
        }
        m_changed.wait_for(lock, std::chrono::milliseconds(20));
    }
    if (m_stop || m_seekOffset >= 0)
        return;
    // With a picture, the video sets the clock.
    if (m_videoIndex < 0)
        queued(at);
    else if (std::isnan(m_firstAudio))
        m_firstAudio = at;
    m_sound.write(std::move(samples), at);
    if (m_videoIndex < 0 && m_clockStarted && !m_reported) {
        m_reported = true;
        lock.unlock();
        JavaThread java;
        m_player->started(java.env(), "radio");
    }
}

// Called with m_mutex held, with the time of each queued frame: starts the
// clock once enough is queued, and starts over on a jump in the timestamps.
void Session::queued(double at)
{
    if (!std::isnan(m_last) && std::fabs(at - m_last) > MaxJump)
        startOver();
    m_last = at;
    if (std::isnan(m_start))
        m_start = at;
    if (!m_clockStarted && at - m_start >= Preroll)
        startClock();
}

void Session::startClock()
{
    m_clockStarted = true;
    m_systemStart = now();
    m_pausedAt = m_paused ? m_systemStart : NAN;
    if (!m_paused)
        m_sound.start();
    m_changed.notify_all();
}

void Session::startOver()
{
    m_sound.pause();
    m_sound.flush();
    for (Picture &p : m_pictures)
        av_frame_free(&p.frame);
    m_pictures.clear();
    m_clockStarted = false;
    m_start = NAN;
    m_heldAt = NAN;
    m_last = NAN;
    m_firstAudio = NAN;
}

// Called with m_mutex held. The sound's time while it plays, else the system's.
double Session::clock() const
{
    if (!m_clockStarted)
        return NAN;
    if (!std::isnan(m_heldAt))
        return m_heldAt;
    const double heard = m_sound.clock();
    if (!std::isnan(heard))
        return heard;
    const double t = std::isnan(m_pausedAt) ? now() : m_pausedAt;
    return m_start + (t - m_systemStart);
}

// The drawing thread: shows each picture at its time.
void Session::show()
{
    JavaThread java;
    std::unique_lock lock(m_mutex);
    while (!m_stop) {
        if (m_pictures.empty() || !m_clockStarted) {
            m_changed.wait_for(lock, std::chrono::milliseconds(50));
            continue;
        }
        Picture p = m_pictures.front();
        const double t = clock();
        if (!std::isnan(t) && p.at > t) {
            const double wait = std::min(p.at - t, 0.05);
            m_changed.wait_for(lock, std::chrono::microseconds(int64_t(wait * 1e6)));
            continue;
        }
        m_pictures.pop_front();
        m_changed.notify_all();
        // Late ones are dropped, but never the first.
        if (!std::isnan(t) && t - p.at > Late && m_reported) {
            av_frame_free(&p.frame);
            continue;
        }
        lock.unlock();
        draw(p.frame);
        if (!m_reported) {
            m_reported = true;
            m_player->started(java.env(), videoInfo(m_videoCtx, p.frame));
        }
        av_frame_free(&p.frame);
        lock.lock();
    }
}

void Session::draw(const AVFrame *frame)
{
    const AVRational sar = frame->sample_aspect_ratio;
    const double ratio = sar.num > 0 && sar.den > 0 ? double(sar.num) / sar.den : 1;
    const int width = int(std::lround(frame->width * ratio));
    if (width != m_videoWidth || frame->height != m_videoHeight) {
        m_videoWidth = width;
        m_videoHeight = frame->height;
        JavaThread java;
        m_player->videoSize(java.env(), width, frame->height);
    }
    m_sws = sws_getCachedContext(m_sws, frame->width, frame->height, AVPixelFormat(frame->format), frame->width,
                                 frame->height, AV_PIX_FMT_RGB0, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!m_sws)
        return;
    // BT.709 for HD, BT.601 for SD when the stream doesn't say.
    int space = frame->colorspace;
    if (space == AVCOL_SPC_UNSPECIFIED)
        space = frame->height > 576 ? AVCOL_SPC_BT709 : AVCOL_SPC_BT470BG;
    const int *coefficients = sws_getCoefficients(space);
    sws_setColorspaceDetails(m_sws, coefficients, frame->color_range == AVCOL_RANGE_JPEG, coefficients, 1, 0,
                             1 << 16, 1 << 16);
    m_player->draw(frame->width, frame->height, [&](uint8_t *bits, int stride) {
        uint8_t *planes[1] = {bits};
        int strides[1] = {stride};
        sws_scale(m_sws, frame->data, frame->linesize, 0, frame->height, planes, strides);
    });
}

std::vector<std::string> split(JNIEnv *env, jstring list)
{
    std::vector<std::string> parts;
    const char *chars = env->GetStringUTFChars(list, nullptr);
    std::stringstream in(chars);
    env->ReleaseStringUTFChars(list, chars);
    std::string part;
    while (std::getline(in, part, ','))
        if (!part.empty())
            parts.push_back(part);
    return parts;
}

}

extern "C" {

JNIEXPORT jint JNI_OnLoad(JavaVM *vm, void *)
{
    javaVm = vm;
    // MediaCodec through FFmpeg needs Java.
    av_jni_set_java_vm(vm, nullptr);
    av_log_set_callback(ffmpegLog);
    return JNI_VERSION_1_6;
}

JNIEXPORT jlong JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeCreate(JNIEnv *env, jobject self)
{
    return reinterpret_cast<jlong>(new Player(env, self));
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeRelease(JNIEnv *, jobject, jlong handle)
{
    delete reinterpret_cast<Player *>(handle);
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSetSurface(JNIEnv *env, jobject, jlong handle,
                                                                             jobject surface)
{
    reinterpret_cast<Player *>(handle)->setWindow(surface ? ANativeWindow_fromSurface(env, surface) : nullptr);
}

// With a ring path and capacity, live TV goes through the timeshift ring.
JNIEXPORT jboolean JNICALL Java_io_github_issue_qsatip_TvPlayer_nativePlayLive(JNIEnv *env, jobject, jlong handle,
                                                                               jstring languages, jstring ring,
                                                                               jlong capacity)
{
    qsatip::Stream stream = openCurrentStream();
    if (!stream.valid())
        return false;
    std::shared_ptr<TsSource> source = std::make_shared<LiveSource>(stream);
    if (capacity > 0) {
        const char *path = env->GetStringUTFChars(ring, nullptr);
        source = std::make_shared<RingSource>(source, path, capacity);
        env->ReleaseStringUTFChars(ring, path);
    }
    reinterpret_cast<Player *>(handle)->play(source, split(env, languages));
    return true;
}

JNIEXPORT jdoubleArray JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeProgress(JNIEnv *env, jobject, jlong handle)
{
    const std::array<double, 4> p = reinterpret_cast<Player *>(handle)->progress();
    jdoubleArray result = env->NewDoubleArray(jsize(p.size()));
    env->SetDoubleArrayRegion(result, 0, jsize(p.size()), p.data());
    return result;
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSeek(JNIEnv *, jobject, jlong handle, jdouble position)
{
    reinterpret_cast<Player *>(handle)->seek(position);
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeGoLive(JNIEnv *, jobject, jlong handle)
{
    reinterpret_cast<Player *>(handle)->goLive();
}

JNIEXPORT jboolean JNICALL Java_io_github_issue_qsatip_TvPlayer_nativePlayFile(JNIEnv *env, jobject, jlong handle,
                                                                               jstring path, jboolean growing,
                                                                               jstring languages)
{
    const char *chars = env->GetStringUTFChars(path, nullptr);
    auto source = std::make_shared<FileSource>(chars, growing);
    env->ReleaseStringUTFChars(path, chars);
    if (!source->isOpen())
        return false;
    reinterpret_cast<Player *>(handle)->play(source, split(env, languages));
    return true;
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeStop(JNIEnv *, jobject, jlong handle)
{
    reinterpret_cast<Player *>(handle)->stop();
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSetPaused(JNIEnv *, jobject, jlong handle,
                                                                            jboolean paused)
{
    reinterpret_cast<Player *>(handle)->setPaused(paused);
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSelectAudio(JNIEnv *, jobject, jlong handle,
                                                                              jint index)
{
    reinterpret_cast<Player *>(handle)->selectAudio(index);
}

}
