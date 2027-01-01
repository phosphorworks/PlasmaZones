// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style
import org.plasmazones.controlmodule

/**
 * The section KWin of the plasmazones module on the Workspaces page of the
 * placement module (extension "workspacesRebindKWinShortcuts"). While dynamic
 * workspaces run, the daemon takes the shortcuts of the six actions of
 * kwinDesktopActions() (host/kwinworkspacehost.cpp).
 */
SettingSection {
    id: root

    /// The domain of the section, with the key `rebindKWinShortcuts`.
    required property QtObject domain

    readonly property bool _rebindEnabled: root.domain !== null && root.domain.values !== undefined && Boolean(root.domain.values.rebindKWinShortcuts)

    objectName: "kwinDesktopShortcutsSection"
    text: "KWin"
    source: "PlasmaZones"

    SettingGroup {
        width: parent.width

        SettingRow {
            objectName: "rowRebindKWinShortcuts"
            text: PlasmaZonesI18n.i18n("Replace KWin workspace shortcuts")

            Style.Switch {
                id: rebindSwitch

                objectName: "rebindKWinShortcutsSwitch"
                Accessible.name: PlasmaZonesI18n.i18n("Replace KWin workspace shortcuts")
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
}
