// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style
import org.plasmazones.controlmodule

/**
 * The Rendering section of the plasmazones module on the General page of the
 * placement module (extension "rendering"): the GPU that plasmazonesd draws
 * its overlays on. The daemon always draws through Vulkan, and reads the
 * setting when it starts.
 */
SettingSection {
    id: root

    /// The RenderingDomain of the section.
    required property QtObject domain

    readonly property var _gpus: root.domain && root.domain.availableGpus ? root.domain.availableGpus : []
    readonly property string _storedGpu: root.domain && root.domain.values ? String(root.domain.values.gpuDevice ?? "") : ""
    readonly property bool _daemonRunning: root.domain !== null && root.domain.daemonRunning === true
    readonly property string _startupGpu: root.domain ? String(root.domain.startupGpuDevice ?? "") : ""

    function _gpuIndexFor(value: string): int {
        const list = root._gpus;
        if (!list)
            return -1;
        for (let i = 0; i < list.length; ++i) {
            if (list[i] && String(list[i].value ?? "") === value)
                return i;
        }
        return -1;
    }

    objectName: "renderingSection"
    text: PlasmaZonesI18n.i18n("Rendering")

    SettingGroup {
        width: parent.width

        SettingRow {
            id: gpuDeviceRow

            // The host scopes the anchors of a section with the id of its
            // module.
            readonly property string searchAnchor: "plasmazones:gpuDevice"
            property Item _anchorRegistry: null

            function _registerSearchAnchor(): void {
                if (gpuDeviceRow._anchorRegistry !== null)
                    return;
                for (let p = gpuDeviceRow.parent; p; p = p.parent) {
                    if (typeof p.registerSearchAnchor === "function") {
                        p.registerSearchAnchor(gpuDeviceRow.searchAnchor, gpuDeviceRow);
                        gpuDeviceRow._anchorRegistry = p;
                        return;
                    }
                }
            }

            function _unregisterSearchAnchor(): void {
                if (gpuDeviceRow._anchorRegistry !== null && typeof gpuDeviceRow._anchorRegistry.unregisterSearchAnchor === "function")
                    gpuDeviceRow._anchorRegistry.unregisterSearchAnchor(gpuDeviceRow.searchAnchor, gpuDeviceRow);
                gpuDeviceRow._anchorRegistry = null;
            }

            objectName: "rowGpuDevice"
            text: PlasmaZonesI18n.i18n("Rendering device")

            Component.onCompleted: Qt.callLater(gpuDeviceRow._registerSearchAnchor)
            Component.onDestruction: gpuDeviceRow._unregisterSearchAnchor()

            Style.ComboBox {
                id: gpuDeviceCombo

                objectName: "gpuDeviceCombo"
                enabled: !root._daemonRunning
                // Device names are machine data of any length, so the closed
                // field has a fixed width and elides long names. The popup
                // grows wider so options stay readable.
                width: 240
                Accessible.name: PlasmaZonesI18n.i18n("Rendering device")
                model: root._gpus.map(g => String(g.text ?? ""))

                Binding {
                    target: gpuDeviceCombo
                    property: "currentIndex"
                    value: root._gpuIndexFor(root._storedGpu)
                    when: !gpuDeviceCombo.popup.visible
                    restoreMode: Binding.RestoreNone
                }

                Binding {
                    target: gpuDeviceCombo.popup
                    property: "width"
                    value: Math.max(gpuDeviceCombo.width, 320)
                    restoreMode: Binding.RestoreNone
                }

                Binding {
                    target: gpuDeviceCombo.popup
                    property: "x"
                    value: gpuDeviceCombo.width - gpuDeviceCombo.popup.width
                    restoreMode: Binding.RestoreNone
                }

                Binding {
                    target: gpuDeviceCombo.popup
                    property: "leftMargin"
                    value: Metrics.space8
                    restoreMode: Binding.RestoreNone
                }

                Binding {
                    target: gpuDeviceCombo.popup
                    property: "rightMargin"
                    value: Metrics.space8
                    restoreMode: Binding.RestoreNone
                }

                onModelChanged: {
                    if (!popup.visible)
                        currentIndex = root._gpuIndexFor(root._storedGpu);
                }

                // `enabled` does not reach a popup that is open already, so
                // a daemon that starts while it is open is checked here. The
                // combo box changed currentIndex before activated(), so a
                // refusal puts the shown value back.
                onActivated: idx => {
                    if (!root.domain || root._daemonRunning || idx < 0 || idx >= root._gpus.length) {
                        currentIndex = root._gpuIndexFor(root._storedGpu);
                        return;
                    }
                    const picked = String(root._gpus[idx].value ?? "");
                    root.domain.setValue("gpuDevice", picked);
                    if (root._storedGpu !== picked)
                        currentIndex = root._gpuIndexFor(root._storedGpu);
                }
            }
        }
    }

    InlineMessage {
        id: renderingNotice

        objectName: "renderingNotice"
        width: parent.width
        kind: "info"
        text: root._daemonRunning ? PlasmaZonesI18n.i18n("Stop the daemon to change rendering settings.") : PlasmaZonesI18n.i18n("Rendering changes take effect the next time the daemon starts.")
        visible: root._daemonRunning || root._storedGpu !== root._startupGpu
    }
}
