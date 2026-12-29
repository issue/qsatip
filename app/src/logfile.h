// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

QString logFilePath();
// Starts a new log file, or closes it.
void writeLogFile(bool on);
