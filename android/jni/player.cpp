// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later

// The Android side of the shared player: AAudio plays the sound, MediaCodec
// decodes progressive video straight to the surface where the phone can,
// and FFmpeg's pictures are drawn on the same surface.

#include "TsSource.h"
#include "mp4.h"
#include "session.h"

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>

#include <algorithm>
#include <cstring>
#include <sstream>

qsatip::Stream openCurrentStream();

namespace {

JavaVM *javaVm = nullptr;

// The JNIEnv of this thread. The player's threads are attached on first
// use and detached when they end.
JNIEnv *env()
{
    struct Attached
    {
        JNIEnv *env = nullptr;
        bool attached = false;
        Attached()
        {
            if (javaVm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) != JNI_OK) {
                javaVm->AttachCurrentThread(&env, nullptr);
                attached = true;
            }
        }
        ~Attached()
        {
            if (attached)
                javaVm->DetachCurrentThread();
        }
    };
    thread_local Attached thread;
    return thread.env;
}

// Teletext subtitles, read by the bridge's decoder.
class Teletext : public player::TeletextReader
{
public:
    void feed(const uint8_t *data, int size) override { m_subtitles.feed(data, size); }
    std::vector<player::TextLine> lines(int page) const override
    {
        std::vector<player::TextLine> out;
        for (const auto &line : m_subtitles.lines(page))
            out.push_back({line.text, line.colour});
        return out;
    }

private:
    qsatip::TeletextSubtitles m_subtitles;
};

void logToAndroid(const char *message)
{
    __android_log_write(ANDROID_LOG_INFO, "qsatip.player", message);
}

class AAudioSound : public player::Sound
{
public:
    ~AAudioSound() override { close(); }

    bool open(int rate) override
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

    void close() override
    {
        if (m_stream) {
            AAudioStream_requestStop(m_stream);
            AAudioStream_close(m_stream);
            m_stream = nullptr;
        }
        flush();
    }

    bool isOpen() const override { return m_stream; }

    bool lost() const override
    {
        return m_stream && AAudioStream_getState(m_stream) == AAUDIO_STREAM_STATE_DISCONNECTED;
    }

    void start() override
    {
        if (m_stream)
            AAudioStream_requestStart(m_stream);
    }

    void pause() override
    {
        if (m_stream)
            AAudioStream_requestPause(m_stream);
    }

protected:
    bool timestamp(int64_t &frame, double &when, bool &running) const override
    {
        int64_t ns = 0;
        if (AAudioStream_getTimestamp(m_stream, CLOCK_MONOTONIC, &frame, &ns) != AAUDIO_OK)
            return false;
        // CLOCK_MONOTONIC is the steady clock player::now() reads.
        when = double(ns) / 1e9;
        running = AAudioStream_getState(m_stream) == AAUDIO_STREAM_STATE_STARTED;
        return true;
    }

private:
    static aaudio_data_callback_result_t callback(AAudioStream *, void *user, void *data, int32_t frames)
    {
        static_cast<AAudioSound *>(user)->fill(static_cast<float *>(data), frames);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    AAudioStream *m_stream = nullptr;
};

class Player;

// MediaCodec, drawing on the surface it was set up with.
class MediaCodecVideo : public player::HardwareVideo
{
public:
    MediaCodecVideo(Player *player, AMediaCodec *codec, ANativeWindow *window);
    ~MediaCodecVideo() override;

    Result send(const AVPacket *packet, int64_t us) override
    {
        const ssize_t index = AMediaCodec_dequeueInputBuffer(m_codec, 0);
        if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER)
            return Again;
        if (index < 0)
            return Failed;
        size_t capacity = 0;
        uint8_t *data = AMediaCodec_getInputBuffer(m_codec, size_t(index), &capacity);
        if (!data || size_t(packet->size) > capacity)
            return Failed;
        memcpy(data, packet->data, size_t(packet->size));
        return AMediaCodec_queueInputBuffer(m_codec, size_t(index), 0, size_t(packet->size), uint64_t(us), 0) == AMEDIA_OK
            ? Done
            : Failed;
    }

    Result receive(int64_t &id, int64_t &us) override
    {
        for (;;) {
            AMediaCodecBufferInfo info;
            const ssize_t index = AMediaCodec_dequeueOutputBuffer(m_codec, &info, 0);
            if (index >= 0) {
                id = index;
                us = info.presentationTimeUs;
                return Done;
            }
            if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED || index == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED)
                continue;
            return index == AMEDIACODEC_INFO_TRY_AGAIN_LATER ? Again : Failed;
        }
    }

    void release(int64_t id, bool render) override { AMediaCodec_releaseOutputBuffer(m_codec, size_t(id), render); }
    void flush() override { AMediaCodec_flush(m_codec); }

    // Draws on a new surface from now on.
    void setWindow(ANativeWindow *window)
    {
        if (window == m_window || AMediaCodec_setOutputSurface(m_codec, window) != AMEDIA_OK)
            return;
        ANativeWindow_acquire(window);
        ANativeWindow_release(m_window);
        m_window = window;
    }

private:
    Player *m_player;
    AMediaCodec *m_codec;
    ANativeWindow *m_window;
};

// What Kotlin holds: the surface, the listener, and the shared player.
class Player : public player::Host
{
public:
    Player(JNIEnv *env, jobject listener) : m_player(this)
    {
        m_listener = env->NewGlobalRef(listener);
        jclass cls = env->GetObjectClass(listener);
        m_onVideoSize = env->GetMethodID(cls, "onVideoSize", "(II)V");
        m_onStarted = env->GetMethodID(cls, "onStarted", "(Ljava/lang/String;)V");
        m_onEnded = env->GetMethodID(cls, "onEnded", "()V");
        m_onTracks = env->GetMethodID(cls, "onAudioTracks", "([I[Ljava/lang/String;[Ljava/lang/String;I)V");
        m_onSubtitleTracks = env->GetMethodID(cls, "onSubtitleTracks", "([I[Ljava/lang/String;[Z[II)V");
        m_onSubtitle = env->GetMethodID(cls, "onSubtitle", "(IIIIII[I[Ljava/lang/String;[I)V");
    }

    ~Player() override
    {
        m_player.stop();
        setWindow(nullptr);
        env()->DeleteGlobalRef(m_listener);
    }

    player::Player &player() { return m_player; }

    // The language of the subtitles shown from the start of the next play().
    std::string subtitleLanguage;

    void setWindow(ANativeWindow *window)
    {
        std::lock_guard lock(m_windowMutex);
        if (m_window)
            ANativeWindow_release(m_window);
        m_window = window;
        m_windowWidth = 0;
        m_windowHeight = 0;
        if (m_codec && window)
            m_codec->setWindow(window);
    }

    void codecGone(MediaCodecVideo *codec)
    {
        std::lock_guard lock(m_windowMutex);
        if (m_codec == codec)
            m_codec = nullptr;
    }

    std::unique_ptr<player::Sound> makeSound() override { return std::make_unique<AAudioSound>(); }

    std::unique_ptr<player::HardwareVideo> makeHardwareVideo(const AVStream *st) override
    {
        const AVCodecParameters *par = st->codecpar;
        const char *mime = nullptr;
        switch (par->codec_id) {
        case AV_CODEC_ID_H264:
            mime = "video/avc";
            break;
        case AV_CODEC_ID_HEVC:
            mime = "video/hevc";
            break;
        case AV_CODEC_ID_MPEG2VIDEO:
            mime = "video/mpeg2";
            break;
        default:
            return nullptr;
        }
        // The surface may come a moment after the stream.
        ANativeWindow *window = nullptr;
        for (int i = 0; i < 20 && !(window = acquireWindow()); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (!window)
            return nullptr;
        AMediaCodec *codec = AMediaCodec_createDecoderByType(mime);
        if (!codec) {
            ANativeWindow_release(window);
            return nullptr;
        }
        AMediaFormat *format = AMediaFormat_new();
        AMediaFormat_setString(format, AMEDIAFORMAT_KEY_MIME, mime);
        AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_WIDTH, par->width);
        AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_HEIGHT, par->height);
        media_status_t status = AMediaCodec_configure(codec, format, window, nullptr, 0);
        AMediaFormat_delete(format);
        if (status == AMEDIA_OK)
            status = AMediaCodec_start(codec);
        char *name = nullptr;
        AMediaCodec_getName(codec, &name);
        player::log("video decoder MediaCodec %s, %dx%d: %s", name ? name : mime, par->width, par->height,
                    status == AMEDIA_OK ? "open" : "failed");
        if (name)
            AMediaCodec_releaseName(codec, name);
        if (status != AMEDIA_OK) {
            AMediaCodec_delete(codec);
            ANativeWindow_release(window);
            return nullptr;
        }
        auto video = std::make_unique<MediaCodecVideo>(this, codec, window);
        std::lock_guard lock(m_windowMutex);
        m_codec = video.get();
        return video;
    }

    // Draws FFmpeg's pictures on the surface, when there is one.
    void draw(const AVFrame *frame) override
    {
        std::lock_guard lock(m_windowMutex);
        if (!m_window)
            return;
        if (frame->width != m_windowWidth || frame->height != m_windowHeight) {
            ANativeWindow_setBuffersGeometry(m_window, frame->width, frame->height,
                                             AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM);
            m_windowWidth = frame->width;
            m_windowHeight = frame->height;
        }
        ANativeWindow_Buffer buffer;
        if (ANativeWindow_lock(m_window, &buffer, nullptr) != 0)
            return;
        m_converter.convert(frame, AV_PIX_FMT_RGB0, static_cast<uint8_t *>(buffer.bits), buffer.stride * 4);
        ANativeWindow_unlockAndPost(m_window);
    }

    void videoSize(int width, int height) override
    {
        env()->CallVoidMethod(m_listener, m_onVideoSize, width, height);
    }

    void started(const std::string &info) override
    {
        JNIEnv *e = env();
        jstring text = e->NewStringUTF(info.c_str());
        e->CallVoidMethod(m_listener, m_onStarted, text);
        e->DeleteLocalRef(text);
    }

    void ended() override { env()->CallVoidMethod(m_listener, m_onEnded); }

    // Kotlin names the languages in the phone's language.
    void tracks(const std::vector<player::AudioTrack> &tracks, int selected) override
    {
        JNIEnv *e = env();
        const jsize n = jsize(tracks.size());
        std::vector<jint> ids;
        for (const player::AudioTrack &t : tracks)
            ids.push_back(t.id);
        jintArray idArray = e->NewIntArray(n);
        e->SetIntArrayRegion(idArray, 0, n, ids.data());
        jclass stringClass = e->FindClass("java/lang/String");
        jobjectArray languageArray = e->NewObjectArray(n, stringClass, nullptr);
        jobjectArray detailArray = e->NewObjectArray(n, stringClass, nullptr);
        for (jsize i = 0; i < n; ++i) {
            jstring l = e->NewStringUTF(tracks[size_t(i)].language.c_str());
            jstring d = e->NewStringUTF(tracks[size_t(i)].detail.c_str());
            e->SetObjectArrayElement(languageArray, i, l);
            e->SetObjectArrayElement(detailArray, i, d);
            e->DeleteLocalRef(l);
            e->DeleteLocalRef(d);
        }
        e->CallVoidMethod(m_listener, m_onTracks, idArray, languageArray, detailArray, selected);
        e->DeleteLocalRef(idArray);
        e->DeleteLocalRef(languageArray);
        e->DeleteLocalRef(detailArray);
        e->DeleteLocalRef(stringClass);
    }

    std::unique_ptr<player::TeletextReader> makeTeletext() override { return std::make_unique<Teletext>(); }

    void subtitleTracks(const std::vector<player::SubtitleTrack> &tracks, int selected) override
    {
        JNIEnv *e = env();
        const jsize n = jsize(tracks.size());
        std::vector<jint> ids;
        std::vector<jint> pages;
        std::vector<jboolean> hearing;
        for (const player::SubtitleTrack &t : tracks) {
            ids.push_back(t.id);
            pages.push_back(t.page);
            hearing.push_back(t.hearingImpaired);
        }
        jintArray idArray = e->NewIntArray(n);
        e->SetIntArrayRegion(idArray, 0, n, ids.data());
        jintArray pageArray = e->NewIntArray(n);
        e->SetIntArrayRegion(pageArray, 0, n, pages.data());
        jbooleanArray hearingArray = e->NewBooleanArray(n);
        e->SetBooleanArrayRegion(hearingArray, 0, n, hearing.data());
        jobjectArray languageArray = strings(e, n, [&](jsize i) { return tracks[size_t(i)].language; });
        e->CallVoidMethod(m_listener, m_onSubtitleTracks, idArray, languageArray, hearingArray, pageArray, selected);
        e->DeleteLocalRef(idArray);
        e->DeleteLocalRef(pageArray);
        e->DeleteLocalRef(hearingArray);
        e->DeleteLocalRef(languageArray);
    }

    // DVB subtitles go as the part of the canvas that isn't clear, in
    // ARGB as Android's Color takes it; teletext as lines.
    void subtitle(const player::Subtitle &sub) override
    {
        JNIEnv *e = env();
        int left = sub.width, top = sub.height, right = -1, bottom = -1;
        for (int y = 0; y < sub.height; ++y) {
            for (int x = 0; x < sub.width; ++x) {
                if (sub.pixels[size_t(y) * size_t(sub.width) + size_t(x)] >> 24) {
                    left = std::min(left, x);
                    right = std::max(right, x);
                    top = std::min(top, y);
                    bottom = std::max(bottom, y);
                }
            }
        }
        jintArray pixels = nullptr;
        int w = 0, h = 0;
        if (right >= 0) {
            w = right - left + 1;
            h = bottom - top + 1;
            std::vector<jint> part(size_t(w) * size_t(h));
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const uint32_t c = sub.pixels[size_t(top + y) * size_t(sub.width) + size_t(left + x)];
                    const uint32_t a = c >> 24;
                    auto plain = [a](uint32_t v) { return a ? std::min<uint32_t>(255, v * 255 / a) : 0; };
                    part[size_t(y) * size_t(w) + size_t(x)] = jint(a << 24 | plain((c >> 16) & 0xff) << 16
                                                                   | plain((c >> 8) & 0xff) << 8 | plain(c & 0xff));
                }
            }
            pixels = e->NewIntArray(jsize(part.size()));
            e->SetIntArrayRegion(pixels, 0, jsize(part.size()), part.data());
        }
        const jsize n = jsize(sub.lines.size());
        jobjectArray lineArray = strings(e, n, [&](jsize i) { return sub.lines[size_t(i)].text; });
        std::vector<jint> colours;
        for (const player::TextLine &line : sub.lines)
            colours.push_back(line.colour);
        jintArray colourArray = e->NewIntArray(n);
        e->SetIntArrayRegion(colourArray, 0, n, colours.data());
        e->CallVoidMethod(m_listener, m_onSubtitle, sub.width, sub.height, left, top, w, h, pixels, lineArray,
                          colourArray);
        if (pixels)
            e->DeleteLocalRef(pixels);
        e->DeleteLocalRef(lineArray);
        e->DeleteLocalRef(colourArray);
    }

private:
    template <typename Get>
    static jobjectArray strings(JNIEnv *e, jsize n, Get get)
    {
        jclass stringClass = e->FindClass("java/lang/String");
        jobjectArray array = e->NewObjectArray(n, stringClass, nullptr);
        for (jsize i = 0; i < n; ++i) {
            jstring s = e->NewStringUTF(get(i).c_str());
            e->SetObjectArrayElement(array, i, s);
            e->DeleteLocalRef(s);
        }
        e->DeleteLocalRef(stringClass);
        return array;
    }

    // The surface, with a reference for the caller; null while there is none.
    ANativeWindow *acquireWindow()
    {
        std::lock_guard lock(m_windowMutex);
        if (m_window)
            ANativeWindow_acquire(m_window);
        return m_window;
    }

    jobject m_listener;
    jmethodID m_onVideoSize;
    jmethodID m_onStarted;
    jmethodID m_onEnded;
    jmethodID m_onTracks;
    jmethodID m_onSubtitleTracks;
    jmethodID m_onSubtitle;
    std::mutex m_windowMutex;
    ANativeWindow *m_window = nullptr;
    int m_windowWidth = 0;
    int m_windowHeight = 0;
    MediaCodecVideo *m_codec = nullptr;
    player::Converter m_converter;
    // Last, so that it stops before the rest goes.
    player::Player m_player;
};

MediaCodecVideo::MediaCodecVideo(Player *player, AMediaCodec *codec, ANativeWindow *window)
    : m_player(player), m_codec(codec), m_window(window)
{
}

MediaCodecVideo::~MediaCodecVideo()
{
    m_player->codecGone(this);
    AMediaCodec_stop(m_codec);
    AMediaCodec_delete(m_codec);
    ANativeWindow_release(m_window);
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

player::Options options(JNIEnv *env, jstring languages)
{
    player::Options options;
    options.languages = split(env, languages);
    return options;
}

player::Player &playerOf(jlong handle)
{
    return reinterpret_cast<Player *>(handle)->player();
}

}

extern "C" {

JNIEXPORT jint JNI_OnLoad(JavaVM *vm, void *)
{
    javaVm = vm;
    player::setLogger(logToAndroid);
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
    player::Options o = options(env, languages);
    o.subtitleLanguage = reinterpret_cast<Player *>(handle)->subtitleLanguage;
    playerOf(handle).play(source, std::move(o));
    return true;
}

JNIEXPORT jdoubleArray JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeProgress(JNIEnv *env, jobject, jlong handle)
{
    const std::array<double, 4> p = playerOf(handle).progress();
    jdoubleArray result = env->NewDoubleArray(jsize(p.size()));
    env->SetDoubleArrayRegion(result, 0, jsize(p.size()), p.data());
    return result;
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSeek(JNIEnv *, jobject, jlong handle, jdouble position)
{
    playerOf(handle).seek(position);
}

JNIEXPORT jint JNICALL Java_io_github_issue_qsatip_Export_nativeMp4(JNIEnv *env, jobject self, jstring recording,
                                                                    jint fd, jstring title)
{
    const char *path = env->GetStringUTFChars(recording, nullptr);
    const char *name = env->GetStringUTFChars(title, nullptr);
    const jmethodID progress = env->GetMethodID(env->GetObjectClass(self), "goOn", "(D)Z");
    const player::Mp4Result result = player::writeMp4(path, fd, name, [&](double done) {
        return bool(env->CallBooleanMethod(self, progress, done));
    });
    env->ReleaseStringUTFChars(recording, path);
    env->ReleaseStringUTFChars(title, name);
    return jint(result);
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeGoLive(JNIEnv *, jobject, jlong handle)
{
    playerOf(handle).goLive();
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
    player::Options o = options(env, languages);
    o.subtitleLanguage = reinterpret_cast<Player *>(handle)->subtitleLanguage;
    playerOf(handle).play(source, std::move(o));
    return true;
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeStop(JNIEnv *, jobject, jlong handle)
{
    playerOf(handle).stop();
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSetPaused(JNIEnv *, jobject, jlong handle,
                                                                            jboolean paused)
{
    playerOf(handle).setPaused(paused);
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSelectAudio(JNIEnv *, jobject, jlong handle,
                                                                              jint index)
{
    playerOf(handle).selectAudio(index);
}

// -1 turns them off; language is kept for the next channels, empty for none.
JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSelectSubtitles(JNIEnv *env, jobject, jlong handle,
                                                                                  jint id, jstring language)
{
    const char *chars = env->GetStringUTFChars(language, nullptr);
    reinterpret_cast<Player *>(handle)->subtitleLanguage = chars;
    env->ReleaseStringUTFChars(language, chars);
    if (id != -2)
        playerOf(handle).selectSubtitles(id);
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSetVideo(JNIEnv *, jobject, jlong handle, jboolean on)
{
    playerOf(handle).setVideo(on);
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_TvPlayer_nativeSetMuted(JNIEnv *, jobject, jlong handle, jboolean muted)
{
    playerOf(handle).setVolume(muted ? 0.0f : 1.0f);
}

}
