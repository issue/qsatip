// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "webpage.h"

bool WebPage::supported()
{
    return false;
}

std::unique_ptr<WebPage> WebPage::create(QWindow *)
{
    return nullptr;
}
