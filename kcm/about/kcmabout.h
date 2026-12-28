// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "settingslauncher.h"

#include <PhosphorWayland/XdgActivation.h>

#include <KQuickConfigModule>
#include <QFuture>
#include <QString>
#include <QtTypes>

#include <functional>
#include <optional>

QT_BEGIN_NAMESPACE
class QWindow;
QT_END_NAMESPACE

namespace PlasmaZones {

/**
 * @brief About sub-KCM — version info, links, settings launcher
 */
class KCMAbout : public KQuickConfigModule
{
    Q_OBJECT

    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString launchError READ launchError NOTIFY launchErrorChanged)

public:
    using TokenRequester = std::move_only_function<QFuture<QString>(QWindow* window, const QString& appId)>;
    static constexpr int DefaultActivationTimeoutMs = 1500;

    KCMAbout(QObject* parent, const KPluginMetaData& data);
    KCMAbout(QObject* parent, const KPluginMetaData& data, KcmSettingsLauncher launcher,
             TokenRequester tokenRequester = {}, int activationTimeoutMs = DefaultActivationTimeoutMs);
    ~KCMAbout() override;

    QString currentVersion() const;
    QString launchError() const;

    Q_INVOKABLE void openSettings(const QString& page = QString());

Q_SIGNALS:
    void launchErrorChanged();

private:
    void startActivation(const QString& page, QFuture<QString> request);
    void completeActivation(quint64 requestId, const QString& page, const QString& activationToken);
    void cancelPendingActivation();
    void launchSettings(const QString& page, const QString& activationToken);
    void setLaunchError(const QString& error);

    KcmSettingsLauncher m_launcher;
    TokenRequester m_tokenRequester;
    QString m_launchError;
    int m_activationTimeoutMs = DefaultActivationTimeoutMs;
    quint64 m_activationRequestId = 0;
    std::optional<QFuture<QString>> m_pendingActivation;
    bool m_destroying = false;
    // Declared last so ~XdgActivation() runs before members that a synchronously
    // finishing continuation could touch during destruction.
    PhosphorWayland::XdgActivation m_xdgActivation;
};

} // namespace PlasmaZones
