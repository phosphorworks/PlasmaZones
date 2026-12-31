// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style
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
SettingSection {
    id: root

    /// The domain of the section, with the key `rebindKWinShortcuts`.
    required property QtObject domain

    readonly property bool _rebindEnabled: root.domain !== null && root.domain.values !== undefined && Boolean(root.domain.values.rebindKWinShortcuts)

    objectName: "kwinDesktopShortcutsSection"
    text: PlasmaZonesI18n.i18n("KWin desktop shortcuts")

    SettingGroup {
        width: parent.width

        SettingRow {
            objectName: "rowRebindKWinShortcuts"
            text: PlasmaZonesI18n.i18n("Replace KWin desktop shortcuts")

            Style.Switch {
                id: rebindSwitch

                objectName: "rebindKWinShortcutsSwitch"
                Accessible.name: PlasmaZonesI18n.i18n("Replace KWin desktop shortcuts")
                onToggled: {
                    if (!root.domain) {
                        rebindSwitch.checked = false;
                        return;
                    }
                    root.domain.setValue("rebindKWinShortcuts", rebindSwitch.checked);
                    rebindSwitch.checked = root._rebindEnabled;
                }

                Binding {
                    target: rebindSwitch
                    property: "checked"
                    value: root._rebindEnabled
                    restoreMode: Binding.RestoreNone
                }
            }
        }
    }

    Text {
        objectName: "kwinDesktopShortcutsNote"
        width: parent.width
        leftPadding: Metrics.padCard
        rightPadding: Metrics.padCard
        text: PlasmaZonesI18n.i18n("While dynamic workspaces are on, clear the shortcuts of six KWin actions that step through every monitor's desktops at once: Switch One Desktop Up, Switch One Desktop Down, Switch One Desktop to the Left, Switch One Desktop to the Right, Walk Through Desktops and Walk Through Desktops (Reverse). The workspace focus shortcuts use the Up and Down chords instead. KWin gets its shortcuts back when the feature is turned off.")
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: Theme.muted
        font.family: Metrics.fontUi
        font.pixelSize: Metrics.textLabel
        font.weight: Metrics.weightBody
        lineHeight: Metrics.lineLabel
        lineHeightMode: Text.FixedHeight
    }
}
