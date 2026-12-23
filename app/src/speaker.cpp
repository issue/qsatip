// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "speaker.h"

#include <QCoreApplication>
#include <QVariantMap>

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include <atomic>
#include <cstring>

using namespace Qt::StringLiterals;

namespace {

// Finds an output by name; false leaves the system's default.
bool findDevice(ma_context *context, const QString &name, ma_device_id *id)
{
    if (name.isEmpty() || name == u"auto")
        return false;
    ma_device_info *outputs = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(context, &outputs, &count, nullptr, nullptr) != MA_SUCCESS)
        return false;
    for (ma_uint32 i = 0; i < count; ++i) {
        if (QString::fromUtf8(outputs[i].name) == name) {
            *id = outputs[i].id;
            return true;
        }
    }
    return false;
}

}

struct Speaker::Device
{
    ma_context context;
    ma_device device;
    bool open = false;
    std::atomic<bool> running{false};
    // Frames given to the device before the last callback, and when.
    std::atomic<int64_t> given{0};
    std::atomic<double> givenAt{0};
    int64_t total = 0;
    int latency = 0;
};

Speaker::Speaker(const QString &device) : m_name(device), m_device(std::make_unique<Device>())
{
}

Speaker::~Speaker()
{
    close();
}

bool Speaker::open(int rate)
{
    close();
    Device &d = *m_device;
    if (ma_context_init(nullptr, 0, nullptr, &d.context) != MA_SUCCESS)
        return false;
    ma_device_id id;
    const bool chosen = findDevice(&d.context, m_name, &id);
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.playback.pDeviceID = chosen ? &id : nullptr;
    config.sampleRate = ma_uint32(rate);
    config.pUserData = this;
    config.dataCallback = [](ma_device *device, void *out, const void *, ma_uint32 frames) {
        auto *self = static_cast<Speaker *>(device->pUserData);
        Device &d = *self->m_device;
        d.givenAt = player::now();
        d.given = d.total;
        self->fill(static_cast<float *>(out), int(frames));
        d.total += frames;
    };
    if (ma_device_init(&d.context, &config, &d.device) != MA_SUCCESS) {
        ma_context_uninit(&d.context);
        return false;
    }
    d.open = true;
    d.total = 0;
    d.given = 0;
    // What the device holds before it is heard.
    d.latency = int(d.device.playback.internalPeriodSizeInFrames * d.device.playback.internalPeriods);
    m_rate = int(d.device.sampleRate);
    return true;
}

void Speaker::close()
{
    Device &d = *m_device;
    if (d.open) {
        ma_device_uninit(&d.device);
        ma_context_uninit(&d.context);
        d.open = false;
        d.running = false;
    }
    flush();
}

bool Speaker::isOpen() const
{
    return m_device->open;
}

void Speaker::start()
{
    Device &d = *m_device;
    if (d.open && ma_device_start(&d.device) == MA_SUCCESS)
        d.running = true;
}

void Speaker::pause()
{
    Device &d = *m_device;
    if (d.open) {
        d.running = false;
        ma_device_stop(&d.device);
    }
}

bool Speaker::timestamp(int64_t &frame, double &when, bool &running) const
{
    const Device &d = *m_device;
    // Up to the last callback the device was given that much; what it held
    // then is still to be heard.
    frame = d.given - d.latency;
    when = d.givenAt;
    running = d.running;
    return frame >= 0 && when > 0;
}

QVariantList Speaker::devices()
{
    QVariantList list{QVariantMap{{u"name"_s, u"auto"_s},
                                  {u"description"_s, QCoreApplication::translate("Speaker", "System default")}}};
    ma_context context;
    if (ma_context_init(nullptr, 0, nullptr, &context) != MA_SUCCESS)
        return list;
    ma_device_info *outputs = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(&context, &outputs, &count, nullptr, nullptr) == MA_SUCCESS) {
        for (ma_uint32 i = 0; i < count; ++i) {
            const QString name = QString::fromUtf8(outputs[i].name);
            list << QVariantMap{{u"name"_s, name}, {u"description"_s, name}};
        }
    }
    ma_context_uninit(&context);
    return list;
}
