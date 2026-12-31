// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dmabuffencewaiter.h"
#include <PhosphorEngineRuntime/Logging.h>

#include <QSocketNotifier>
#include <QTimer>

#include <unistd.h>

namespace PlasmaZones {

DmabufFenceWaiter::DmabufFenceWaiter(int fenceFd, int timeoutMs, QObject* parent)
    : QObject(parent)
    , m_fenceFd(fenceFd)
{
    // A signaled sync_file is level-triggered readable; we disable the notifier
    // in finish() and self-delete, so activated() fires at most once.
    // QSocketNotifier::Read also fires on an error condition on the fd, which it
    // can't distinguish from "signaled" — acceptable here: the buffer is already
    // posted, so the worst case is revealing the thumbnail a frame early, never
    // reading a torn buffer (the caller only reaches this path with a valid dup).
    if (m_fenceFd >= 0) {
        m_notifier = new QSocketNotifier(m_fenceFd, QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, [this]() {
            finish(/*signaled=*/true);
        });
    }
    m_timeoutTimer = new QTimer(this);
    m_timeoutTimer->setSingleShot(true);
    connect(m_timeoutTimer, &QTimer::timeout, this, [this]() {
        finish(/*signaled=*/false);
    });
    m_timeoutTimer->start(timeoutMs);
}

DmabufFenceWaiter::~DmabufFenceWaiter()
{
    if (m_notifier) {
        m_notifier->setEnabled(false);
    }
    closeFenceFd();
}

void DmabufFenceWaiter::cancel()
{
    if (m_done) {
        return;
    }
    m_done = true;
    if (m_notifier) {
        m_notifier->setEnabled(false);
    }
    if (m_timeoutTimer) {
        m_timeoutTimer->stop();
    }
    closeFenceFd();
    deleteLater();
}

void DmabufFenceWaiter::finish(bool signaled)
{
    if (m_done) {
        return; // Notifier, timeout, and cancel can race. First wins.
    }
    m_done = true;
    if (m_notifier) {
        m_notifier->setEnabled(false);
    }
    if (m_timeoutTimer) {
        m_timeoutTimer->stop();
    }
    closeFenceFd();
    deleteLater();
    if (signaled) {
        Q_EMIT ready();
    } else {
        qCWarning(lcOverlay) << "DmabufFenceWaiter: fence did not signal within timeout — dropping thumbnail reveal";
    }
}

void DmabufFenceWaiter::closeFenceFd()
{
    if (m_fenceFd >= 0) {
        ::close(m_fenceFd);
        m_fenceFd = -1;
    }
}

} // namespace PlasmaZones
