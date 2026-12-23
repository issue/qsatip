// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "teletextmodel.h"

TeletextModel::TeletextModel(QObject *parent) : QObject(parent) {}

void TeletextModel::setPid(quint16 pid)
{
    if (pid == m_decoder.pid())
        return;
    m_decoder.setPid(pid);
    m_revision = m_decoder.revision();
    emit availableChanged();
    emit changed();
}

void TeletextModel::feed(const QByteArray &ts)
{
    if (!m_decoder.pid())
        return;
    m_decoder.feed(ts);
    if (m_decoder.revision() != m_revision) {
        m_revision = m_decoder.revision();
        emit changed();
    }
}

QList<int> TeletextModel::links(int number) const
{
    const auto page = m_decoder.page(number);
    if (!page)
        return {0, 0, 0, 0};
    return {page->links[0], page->links[1], page->links[2], page->links[3]};
}
