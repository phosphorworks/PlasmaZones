// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "kcmabout.h"
#include "version.h"

#include <PhosphorPaths/SuiteDirectories.h>

#include <QCoreApplication>
#include <QFuture>
#include <QGuiApplication>
#include <QLocale>
#include <QMetaObject>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QTranslator>

#include <algorithm>
#include <utility>

namespace PlasmaZones {

KCMAbout::KCMAbout(QObject* parent, const KPluginMetaData& data)
    : KCMAbout(parent, data, KcmSettingsLauncher{})
{
}

KCMAbout::KCMAbout(QObject* parent, const KPluginMetaData& data, KcmSettingsLauncher launcher,
                   TokenRequester tokenRequester, int activationTimeoutMs)
    : KQuickConfigModule(parent, data)
    , m_launcher(std::move(launcher))
    , m_tokenRequester(std::move(tokenRequester))
    , m_activationTimeoutMs(std::max(0, activationTimeoutMs))
    , m_xdgActivation(this)
{
    setButtons({});

    // We are a plugin inside systemsettings, which loads no PlasmaZones
    // catalog of its own, so without this every string on this page renders
    // English no matter the locale. Same lookup as the KWin effect uses for
    // the same reason: search the shared data locations rather than paths
    // relative to the host binary, since the host is not ours.
    //
    // The QML side calls qsTr() rather than i18n() precisely so this is all
    // that is needed. i18n() in QML requires a PhosphorLocalizedContext on the
    // engine, which lives in plasmazones_core, and linking that whole library
    // into a minimal About plugin would pull the daemon's world into the
    // systemsettings process to translate nine strings.
    auto* translator = new QTranslator(this);
    const QLocale locale;
    const QStringList dataDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString& dir : dataDirs) {
        if (translator->load(locale, QStringLiteral("plasmazones"), QStringLiteral("_"),
                             dir + QLatin1Char('/') + PhosphorPaths::suiteDirectoryName() + QLatin1Char('/')
                                 + PlasmaZones::AppDirectoryName + QStringLiteral("/translations"))) {
            QCoreApplication::installTranslator(translator);
            break;
        }
    }
}

KCMAbout::~KCMAbout()
{
    m_destroying = true;
    cancelPendingActivation();
}

QString KCMAbout::currentVersion() const
{
    return QStringLiteral(PLASMAZONES_VERSION);
}

QString KCMAbout::launchError() const
{
    return m_launchError;
}

void KCMAbout::openSettings(const QString& page)
{
    cancelPendingActivation();

    if (m_tokenRequester) {
        QWindow* const window = QGuiApplication::focusWindow();
        const QPointer<KCMAbout> guard(this);
        const quint64 beforeId = m_activationRequestId;
        QFuture<QString> request = m_tokenRequester(window, QStringLiteral("org.phosphor_works.Facet"));
        if (!guard || m_destroying || m_activationRequestId != beforeId) {
            request.cancel();
            return;
        }
        startActivation(page, std::move(request));
        return;
    }

    if (m_xdgActivation.isSupported()) {
        QWindow* const window = QGuiApplication::focusWindow();
        startActivation(page, m_xdgActivation.requestToken(window, QStringLiteral("org.phosphor_works.Facet")));
        return;
    }

    launchSettings(page, QString());
}

void KCMAbout::startActivation(const QString& page, QFuture<QString> request)
{
    const quint64 requestId = ++m_activationRequestId;
    m_pendingActivation = request;

    const auto scheduleFinish = [this, requestId, page](const QString& token) {
        if (m_destroying || requestId != m_activationRequestId) {
            return;
        }
        // Hop out of Wayland dispatch so launchSettings() and launchErrorChanged()
        // run on the event loop and are dropped automatically if ~QObject() runs first.
        QMetaObject::invokeMethod(
            this,
            [this, requestId, page, token] {
                completeActivation(requestId, page, token);
            },
            Qt::QueuedConnection);
    };

    request
        .then(this,
              [scheduleFinish](const QFuture<QString>& finished) {
                  const QString token =
                      (!finished.isCanceled() && finished.resultCount() > 0) ? finished.result() : QString();
                  scheduleFinish(token);
              })
        .onCanceled(this, [scheduleFinish] {
            scheduleFinish(QString());
        });

    if (!request.isFinished()) {
        QTimer::singleShot(m_activationTimeoutMs, this, [this, requestId, page] {
            if (m_destroying || requestId != m_activationRequestId || !m_pendingActivation.has_value()) {
                return;
            }
            QFuture<QString> timedOut = std::move(*m_pendingActivation);
            m_pendingActivation.reset();
            ++m_activationRequestId;
            timedOut.cancel();
            if (m_destroying) {
                return;
            }
            launchSettings(page, QString());
        });
    }
}

void KCMAbout::completeActivation(quint64 requestId, const QString& page, const QString& activationToken)
{
    if (m_destroying || requestId != m_activationRequestId || !m_pendingActivation.has_value()) {
        return;
    }
    m_pendingActivation.reset();
    ++m_activationRequestId;
    launchSettings(page, activationToken);
}

void KCMAbout::cancelPendingActivation()
{
    ++m_activationRequestId;
    if (!m_pendingActivation.has_value()) {
        return;
    }
    QFuture<QString> pending = std::move(*m_pendingActivation);
    m_pendingActivation.reset();
    pending.cancel();
}

void KCMAbout::launchSettings(const QString& page, const QString& activationToken)
{
    if (m_launcher.launch(page, activationToken)) {
        setLaunchError(QString());
        return;
    }
    setLaunchError(tr("Cannot open settings. Install the facet package."));
}

void KCMAbout::setLaunchError(const QString& error)
{
    if (m_launchError == error) {
        return;
    }
    m_launchError = error;
    Q_EMIT launchErrorChanged();
}

} // namespace PlasmaZones
