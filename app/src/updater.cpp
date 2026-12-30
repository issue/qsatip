// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "updater.h"

// Builds without Sparkle.
struct Updater::Private
{
};

Updater::Updater(QObject *parent) : QObject(parent) {}
Updater::~Updater() = default;
bool Updater::available() const { return false; }
void Updater::install() {}
void Updater::restart() {}
void Updater::setWaiting(bool) {}
