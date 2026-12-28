// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QVariant>

namespace Facet {

/// QML i18n context for the settings shell. Exposes i18n()/i18nc()/i18np()/
/// i18ncp() with single-pass %1..%5 argument substitution over Qt's
/// translation system, matching the facet catalog context.
class ShellLocalizedContext : public QObject
{
    Q_OBJECT

public:
    explicit ShellLocalizedContext(QObject* parent = nullptr);

    Q_INVOKABLE QString i18n(const QString& text, const QVariant& a1 = QVariant(), const QVariant& a2 = QVariant(),
                             const QVariant& a3 = QVariant(), const QVariant& a4 = QVariant(),
                             const QVariant& a5 = QVariant()) const;

    Q_INVOKABLE QString i18nc(const QString& context, const QString& text, const QVariant& a1 = QVariant(),
                              const QVariant& a2 = QVariant(), const QVariant& a3 = QVariant(),
                              const QVariant& a4 = QVariant(), const QVariant& a5 = QVariant()) const;

    Q_INVOKABLE QString i18np(const QString& singular, const QString& plural, int n) const;

    Q_INVOKABLE QString i18ncp(const QString& context, const QString& singular, const QString& plural, int n) const;

private:
    static QString substituteArgs(QString text, const QVariant& a1, const QVariant& a2, const QVariant& a3,
                                  const QVariant& a4, const QVariant& a5);
};

} // namespace Facet
