// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "whatsnewhistory.h"

#include <hostlogging.h>

#include <QDesktopServices>

#include <utility>

namespace PlasmaZones {

WhatsNew::WhatsNew(PhosphorControl::ModuleHost* host, QObject* parent)
    : WhatsNew(host, {}, {}, parent)
{
}

WhatsNew::WhatsNew(PhosphorControl::ModuleHost* host, QStringList dataDirs, QString stateRoot, QObject* parent)
    : QObject(parent)
    , m_notes(host, std::move(dataDirs), std::move(stateRoot), nullptr)
    , m_urlOpener([](const QUrl& url) {
        return QDesktopServices::openUrl(url);
    })
{
    connect(&m_notes, &PhosphorControl::ModuleReleaseNotes::releasesChanged, this, &WhatsNew::releasesChanged);
    connect(&m_notes, &PhosphorControl::ModuleReleaseNotes::unseenChanged, this, &WhatsNew::hasUnseenChanged);
}

QVariantList WhatsNew::releases() const
{
    return m_notes.releases();
}

bool WhatsNew::failed() const
{
    return m_notes.failed();
}

bool WhatsNew::hasUnseen() const
{
    return m_notes.hasUnseen();
}

int WhatsNew::unseenAppCount() const
{
    return m_notes.unseenAppCount();
}

void WhatsNew::setUrlOpener(UrlOpener opener)
{
    if (opener) {
        m_urlOpener = std::move(opener);
    } else {
        m_urlOpener = [](const QUrl& url) {
            return QDesktopServices::openUrl(url);
        };
    }
}

bool WhatsNew::isModuleUnseen(const QString& moduleId) const
{
    return m_notes.isModuleUnseen(moduleId);
}

QUrl WhatsNew::issueUrl(const QString& number, const QString& appName) const
{
    return m_notes.issueUrl(number, appName);
}

void WhatsNew::refresh()
{
    m_notes.refresh();
}

void WhatsNew::prepareForOpen()
{
    m_notes.prepareForOpen();
}

void WhatsNew::markAllSeen()
{
    m_notes.markAllSeen();
}

bool WhatsNew::openIssue(const QString& number, const QString& appName) const
{
    const QUrl url = m_notes.issueUrl(number, appName);
    if (!url.isValid()) {
        qCWarning(Facet::lcHost) << "Refusing to open invalid What is new issue link:" << number << "for" << appName;
        return false;
    }
    return m_urlOpener(url);
}

} // namespace PlasmaZones
