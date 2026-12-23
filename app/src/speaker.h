// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sound.h"

#include <QString>
#include <QVariantList>

#include <memory>

// The player's sound on the desktop, through miniaudio.
class Speaker : public player::Sound
{
public:
    // device: a name from devices(), or empty for the system's default.
    explicit Speaker(const QString &device);
    ~Speaker() override;

    bool open(int rate) override;
    void close() override;
    bool isOpen() const override;
    void start() override;
    void pause() override;

    // {name, description} of the outputs, the default first as "auto".
    static QVariantList devices();

protected:
    bool timestamp(int64_t &frame, double &when, bool &running) const override;

private:
    struct Device;
    QString m_name;
    std::unique_ptr<Device> m_device;
};
