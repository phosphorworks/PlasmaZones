// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.phosphor.control
import org.plasmazones.controlmodule

/**
 * The KWin desktop shortcuts row of the plasmazones module on the workspace
 * behavior page of the placement module (extension
 * "workspacesRebindKWinShortcuts").
 *
 * The six actions are the daemon's kwinDesktopActions()
 * (daemon/workspaces.cpp). The text names them, because the user has to
 * find them in System Settings to check or undo the change.
 */
SettingsCard {
    id: root

    /// The domain of the section, with the key `rebindKWinShortcuts`.
    required property QtObject domain

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        SettingsRow {
            title: PlasmaZonesI18n.i18n("Replace KWin desktop shortcuts")
            description: PlasmaZonesI18n.i18n("While dynamic workspaces are on, clear the shortcuts of six KWin actions that step through every monitor's desktops at once: Switch One Desktop Up, Switch One Desktop Down, Switch One Desktop to the Left, Switch One Desktop to the Right, Walk Through Desktops and Walk Through Desktops (Reverse). The workspace focus shortcuts use the Up and Down chords instead. KWin gets its shortcuts back when the feature is turned off.")

            SettingsSwitch {
                accessibleName: PlasmaZonesI18n.i18n("Replace KWin desktop shortcuts")
                checked: root.domain.values.rebindKWinShortcuts
                onToggled: function (newValue) {
                    root.domain.setValue("rebindKWinShortcuts", newValue);
                }
            }
        }
    }
}
