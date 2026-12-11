// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QVariant>
#include <qqmlintegration.h>

namespace PlasmaZones {

/**
 * The translations of the QML of the plasmazones module, as the QML singleton
 * `PlasmaZonesI18n`. A section calls `PlasmaZonesI18n.i18n("Text %1", value)`.
 * The text goes through QCoreApplication::translate() in the context
 * "plasmazones". This is the context of the strings of PlasmaZones in the
 * catalog of the module (control-module-plasmazones). The QML of the module
 * runs in the engine of the host, whose own i18n() can have another context.
 * So the module does not use it.
 *
 * %1 to %5 take the arguments in order. The arguments end at the first one
 * that is not set (undefined from QML). So a later argument never moves into
 * the place of an earlier one, and its marker stays in the text.
 */
class PlasmaZonesQmlI18n : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PlasmaZonesI18n)
    QML_SINGLETON

public:
    explicit PlasmaZonesQmlI18n(QObject* parent = nullptr);

    /// The translation context of the strings of the module.
    static const char* context();

    Q_INVOKABLE QString i18n(const QString& text, const QVariant& a1 = QVariant(), const QVariant& a2 = QVariant(),
                             const QVariant& a3 = QVariant(), const QVariant& a4 = QVariant(),
                             const QVariant& a5 = QVariant()) const;
    Q_INVOKABLE QString i18nc(const QString& disambiguation, const QString& text, const QVariant& a1 = QVariant(),
                              const QVariant& a2 = QVariant(), const QVariant& a3 = QVariant(),
                              const QVariant& a4 = QVariant(), const QVariant& a5 = QVariant()) const;

    /// Put the arguments in place of %1 to %5 of @p text, in one pass, so a
    /// value that holds "%2" is not changed again.
    static QString substituteArgs(const QString& text, const QVariantList& args);
};

} // namespace PlasmaZones
