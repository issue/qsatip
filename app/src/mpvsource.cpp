// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "mpvsource.h"

#include <QHash>
#include <QMutex>

#include <mpv/client.h>
#include <mpv/stream_cb.h>

#include <atomic>
#include <cstring>

namespace {

QMutex g_mutex;
QHash<quint64, std::shared_ptr<satip::TsBuffer>> g_pending;
quint64 g_nextKey = 1;

struct Reader
{
    std::shared_ptr<satip::TsBuffer> buffer;
    std::atomic<bool> cancelled{false};
};

int64_t readFn(void *cookie, char *buf, uint64_t size)
{
    auto *r = static_cast<Reader *>(cookie);
    while (!r->cancelled) {
        const qsizetype n = r->buffer->read(buf, qsizetype(size));
        if (n > 0)
            return n;
        r->buffer->waitForData(100);
    }
    return -1;
}

void closeFn(void *cookie)
{
    delete static_cast<Reader *>(cookie);
}

void cancelFn(void *cookie)
{
    auto *r = static_cast<Reader *>(cookie);
    r->cancelled = true;
    r->buffer->wakeReaders();
}

int openFn(void *, char *uri, mpv_stream_cb_info *info)
{
    const QString url = QString::fromUtf8(uri);
    const quint64 key = url.mid(int(std::strlen("satip://"))).toULongLong();
    std::shared_ptr<satip::TsBuffer> buffer;
    {
        QMutexLocker lock(&g_mutex);
        buffer = g_pending.take(key);
    }
    if (!buffer)
        return MPV_ERROR_LOADING_FAILED;
    auto *r = new Reader;
    r->buffer = std::move(buffer);
    info->cookie = r;
    info->read_fn = &readFn;
    info->close_fn = &closeFn;
    info->cancel_fn = &cancelFn;
    // No seek or size: it is live.
    return 0;
}

}

void MpvSource::install(mpv_handle *mpv)
{
    mpv_stream_cb_add_ro(mpv, "satip", nullptr, &openFn);
}

QString MpvSource::add(std::shared_ptr<satip::TsBuffer> buffer)
{
    QMutexLocker lock(&g_mutex);
    const quint64 key = g_nextKey++;
    g_pending.insert(key, std::move(buffer));
    // Anything mpv never opened is old by now.
    for (auto it = g_pending.begin(); it != g_pending.end();)
        it = it.key() + 8 < key ? g_pending.erase(it) : std::next(it);
    return QStringLiteral("satip://%1").arg(key);
}
