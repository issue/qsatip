// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringList>

class QCoreApplication;

// Each command parses its own options from the arguments after its name.
int runDiscover(QCoreApplication &app, const QStringList &arguments);
int runTune(QCoreApplication &app, const QStringList &arguments);
int runSi(QCoreApplication &app, const QStringList &arguments);
