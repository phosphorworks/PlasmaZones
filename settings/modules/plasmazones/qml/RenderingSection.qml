// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.phosphor.control
import org.plasmazones.controlmodule

/**
 * The Rendering section of the plasmazones module on the General page of the
 * placement module (extension "rendering"): the GPU that plasmazonesd draws
 * its overlays on. The daemon always draws through Vulkan, and reads the
 * setting when it starts.
 */
SettingsCard {
    id: root

    /// The RenderingDomain of the section.
    required property QtObject domain

    headerText: PlasmaZonesI18n.i18n("Rendering")
    collapsible: true

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        SettingsRow {
            title: PlasmaZonesI18n.i18n("Rendering device")
            description: PlasmaZonesI18n.i18n("GPU that draws the zone overlays and on-screen displays. Automatic lets the graphics driver decide. KWin composites window contents, so those are unaffected.")
            // The host scopes the anchors of a section with the id of its
            // module.
            searchAnchor: "plasmazones:gpuDevice"

            WideComboBox {
                enabled: !root.domain.daemonRunning
                // Device names are machine data of any length, and the
                // control slot of SettingsRow does not clip, so the closed
                // field has a fixed width. The popup takes the width of the
                // widest item.
                width: Kirigami.Units.gridUnit * 14
                Accessible.name: PlasmaZonesI18n.i18n("Rendering device")
                textRole: "text"
                valueRole: "value"
                model: root.domain.availableGpus
                storedValue: root.domain.values.gpuDevice
                // `enabled` does not reach a popup that is open already, so
                // a daemon that starts while it is open is checked here. The
                // combo box changed currentIndex before activated(), so a
                // refusal puts the shown value back.
                onActivated: {
                    if (root.domain.daemonRunning) {
                        revertToStoredValue();
                        return;
                    }
                    root.domain.setValue("gpuDevice", currentValue);
                }
            }
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            // The inset of SettingsRow, so the message lines up with the row.
            Layout.leftMargin: Kirigami.Units.largeSpacing
            Layout.rightMargin: Kirigami.Units.largeSpacing
            type: Kirigami.MessageType.Information
            text: root.domain.daemonRunning ? PlasmaZonesI18n.i18n("Stop the daemon to change rendering settings.") : PlasmaZonesI18n.i18n("Rendering changes take effect the next time the daemon starts.")
            visible: root.domain.daemonRunning || root.domain.values.gpuDevice !== root.domain.startupGpuDevice
        }
    }
}
