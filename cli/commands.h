// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringList>

#include <functional>

class QCoreApplication;

// Each command parses its own options from the arguments after its name.
int runDiscover(QCoreApplication &app, const QStringList &arguments);
int runTune(QCoreApplication &app, const QStringList &arguments);
int runScan(QCoreApplication &app, const QStringList &arguments);
int runSi(QCoreApplication &app, const QStringList &arguments);

// Runs the event loop until done() is true or timeoutMs (-1: no limit) has passed.
// processEvents() with a time limit would not wait and spin instead.
bool waitUntil(const std::function<bool()> &done, int timeoutMs = -1);
