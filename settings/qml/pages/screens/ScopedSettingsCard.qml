// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.phosphor.control

// A settings card of the page kit of org.phosphor.control with the monitor
// scope chip after its title. The chip picks the monitor that the rows of the
// card edit. Bind the values of the rows to the scope through a
// PerScreenOverrideHelper, so they show the chosen monitor. The chip is made
// only when `scope` and `scopeOverrides` are both set.
//
// A page that imports org.phosphor.control gets the SettingsCard of the kit,
// which has no scope chip of its own. So such a page uses this card for a
// per-monitor card.
SettingsCard {
    id: root

    /// The per-monitor scope (MonitorScope): the chosen monitor.
    property QtObject scope: null
    /// The per-monitor overrides (PerScreenOverrides) of the page.
    property QtObject scopeOverrides: null
    /// The section of the overrides that the chip shows the state of.
    property string scopeSection: ""

    headerAccessory: root.scope !== null && root.scopeOverrides !== null ? chipComponent : null

    Component {
        id: chipComponent

        MonitorScopeChip {
            scope: root.scope
            overrides: root.scopeOverrides
            section: root.scopeSection
        }
    }
}
