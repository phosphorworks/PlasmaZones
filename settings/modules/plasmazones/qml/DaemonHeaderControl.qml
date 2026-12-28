// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.phosphor.animation
import org.phosphor.control as PhosphorUi
import org.plasmazones.controlmodule

// Daemon status indicator and toggle contributed to SettingsAppWindow's header
// trailing area by the plasmazones control module. Keeps the exact pulsing dot,
// Running/Stopped label, switch, and stop confirmation dialog from the legacy
// shell header.
RowLayout {
    id: root

    /// The DaemonController injected by SettingsAppWindow's header control loader.
    required property QtObject headerObject
    /// Optional ApplicationController injected by SettingsAppWindow.
    property QtObject settingsApp: null

    readonly property bool _running: root.headerObject !== null && root.headerObject.running === true
    readonly property bool _busy: root.headerObject !== null && root.headerObject.busy === true
    readonly property bool _workspacesAvailable: root.headerObject !== null && root.headerObject.workspacesAvailable === true
    property Window _heldWindow: null

    Kirigami.Theme.colorSet: Kirigami.Theme.Header
    Kirigami.Theme.inherit: false
    spacing: Kirigami.Units.smallSpacing

    Rectangle {
        id: daemonDot

        Layout.alignment: Qt.AlignVCenter
        implicitWidth: Kirigami.Units.smallSpacing * 1.5
        implicitHeight: Kirigami.Units.smallSpacing * 1.5
        width: implicitWidth
        height: implicitHeight
        radius: width / 2
        color: root._running ? Kirigami.Theme.positiveTextColor : Kirigami.Theme.negativeTextColor

        SequentialAnimation on opacity {
            loops: Animation.Infinite
            running: root._running
            // The pulse can stop mid-cycle (daemon toggled off), which
            // would freeze the dot at a partial opacity.
            onRunningChanged: if (!running)
                daemonDot.opacity = 1

            PhosphorMotionAnimation {
                from: 1
                to: 0.4
                profile: "widget.pulse.slow"
            }

            PhosphorMotionAnimation {
                from: 0.4
                to: 1
                profile: "widget.pulse.slow"
            }
        }
    }

    Label {
        text: root._running ? PlasmaZonesI18n.i18n("Running") : PlasmaZonesI18n.i18n("Stopped")
        opacity: 0.7
        Layout.alignment: Qt.AlignVCenter
    }

    PhosphorUi.SettingsSwitch {
        Layout.alignment: Qt.AlignVCenter
        checked: root._running
        enabled: root.headerObject !== null && !root._busy
        accessibleName: PlasmaZonesI18n.i18n("Toggle daemon")
        // The switch follows the daemon and never toggles itself.
        // Turning it off stops every placement mode for the whole
        // session, so the prompt asks first. Turning it on starts the
        // daemon at once.
        onToggled: function (newValue) {
            if (!root.headerObject)
                return;
            if (newValue)
                root.headerObject.setEnabled(true);
            else
                daemonStopConfirm.open();
        }
    }

    Kirigami.PromptDialog {
        id: daemonStopConfirm

        title: PlasmaZonesI18n.i18n("Stop daemon?")
        // Names dynamic workspaces only where the build has them.
        subtitle: root._workspacesAvailable ? PlasmaZonesI18n.i18n("Stopping the PlasmaZones daemon disables window snapping, tiling, scrolling and dynamic workspaces until you start it again.") : PlasmaZonesI18n.i18n("Stopping the PlasmaZones daemon disables window snapping, tiling and scrolling until you start it again.")
        standardButtons: Kirigami.Dialog.Cancel
        customFooterActions: [
            Kirigami.Action {
                text: PlasmaZonesI18n.i18n("Stop daemon")
                icon.name: "system-shutdown"
                onTriggered: {
                    if (root.headerObject)
                        root.headerObject.setEnabled(false);
                    daemonStopConfirm.close();
                }
            }
        ]
        onVisibleChanged: {
            if (visible) {
                const win = root.Window.window;
                if (win && typeof win.holdHistoryInput === "function") {
                    root._heldWindow = win;
                    win.holdHistoryInput(daemonStopConfirm);
                }
            } else if (root._heldWindow) {
                const win = root._heldWindow;
                root._heldWindow = null;
                if (typeof win.releaseHistoryInput === "function")
                    win.releaseHistoryInput(daemonStopConfirm);
            }
        }
        Component.onDestruction: {
            if (root._heldWindow) {
                const win = root._heldWindow;
                root._heldWindow = null;
                if (typeof win.releaseHistoryInput === "function")
                    win.releaseHistoryInput(daemonStopConfirm);
            }
        }
    }
}
