// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/PageController.h>

namespace PlasmaZones {

/// The controller of the About page of the plasmazones module. The page
/// holds no settings, so it is never dirty, and an Apply or a Discard has
/// nothing to do.
class AboutPageController : public PhosphorControl::PageController
{
    Q_OBJECT
    /// The version of PlasmaZones that the module was built with, which is
    /// not always the version of the host program.
    Q_PROPERTY(QString version READ version CONSTANT)

public:
    explicit AboutPageController(const QString& id, QObject* parent = nullptr);

    QString version() const;

    bool isDirty() const override;

public Q_SLOTS:
    void apply() override;
    void discard() override;
};

} // namespace PlasmaZones
