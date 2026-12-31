// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Phosphor.Design
import Phosphor.Style as Style
import org.plasmazones.controlmodule

// Daemon status indicator and toggle contributed to SettingsAppWindow's header
// trailing area by the plasmazones control module. Keeps the pulsing dot,
// Running/Stopped label, switch, and stop confirmation dialog.
RowLayout {
    id: root

    /// The DaemonController injected by SettingsAppWindow's header control loader.
    required property QtObject headerObject
    /// Optional ApplicationController injected by SettingsAppWindow.
    property QtObject settingsApp: null

    readonly property bool _running: root.headerObject !== null && root.headerObject.running === true
    readonly property bool _busy: root.headerObject !== null && root.headerObject.busy === true
    readonly property bool _workspacesAvailable: root.headerObject !== null && root.headerObject.workspacesAvailable === true
    readonly property Item _overlay: T.Overlay.overlay
    property Window _heldWindow: null
    property bool _stopSubmitted: false

    objectName: "daemonHeaderControl"
    spacing: Metrics.space8

    Rectangle {
        id: daemonDot

        objectName: "daemonStatusDot"
        Layout.alignment: Qt.AlignVCenter
        implicitWidth: Metrics.space8
        implicitHeight: Metrics.space8
        width: implicitWidth
        height: implicitHeight
        radius: width / 2
        color: root._running ? Theme.success : Theme.danger

        SequentialAnimation on opacity {
            loops: Animation.Infinite
            running: root._running && !Motion.reduced
            // The pulse can stop mid-cycle (daemon toggled off or reduced motion),
            // which would freeze the dot at a partial opacity.
            onRunningChanged: if (!running)
                daemonDot.opacity = 1

            Fade {
                from: 1
                to: 0.4
                duration: Motion.glowFade
            }

            Fade {
                from: 0.4
                to: 1
                duration: Motion.glowFade
            }
        }
    }

    Text {
        id: daemonStatusLabel

        objectName: "daemonStatusLabel"
        Layout.alignment: Qt.AlignVCenter
        text: root._running ? PlasmaZonesI18n.i18n("Running") : PlasmaZonesI18n.i18n("Stopped")
        textFormat: Text.PlainText
        color: Theme.muted
        font.family: Metrics.fontUi
        font.pixelSize: Metrics.textBody
        font.weight: Metrics.weightBody
    }

    Style.Switch {
        id: daemonSwitch

        objectName: "daemonToggleSwitch"
        Layout.alignment: Qt.AlignVCenter
        enabled: root.headerObject !== null && !root._busy
        Accessible.name: PlasmaZonesI18n.i18n("Toggle daemon")
        // The switch follows the daemon and never toggles itself.
        // Turning it off stops every placement mode for the whole
        // session, so the prompt asks first. Turning it on starts the
        // daemon at once.
        onToggled: {
            const wantRunning = daemonSwitch.checked;
            daemonSwitch.checked = root._running;
            if (!root.headerObject)
                return;
            if (wantRunning)
                root.headerObject.setEnabled(true);
            else
                daemonStopConfirm.open();
        }

        Binding {
            target: daemonSwitch
            property: "checked"
            value: root._running
            restoreMode: Binding.RestoreNone
        }
    }

    T.Popup {
        id: daemonStopConfirm

        objectName: "daemonStopConfirmPopup"
        modal: true
        dim: true
        focus: true
        padding: 0
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
        parent: root._overlay ?? root
        anchors.centerIn: parent
        width: {
            const host = root._overlay ?? parent;
            return Math.min(daemonStopConfirmCard.implicitWidth, host && host.width > 0 ? Math.max(280, host.width - 2 * Metrics.pageMargin) : daemonStopConfirmCard.implicitWidth);
        }
        height: {
            const host = root._overlay ?? parent;
            return Math.min(daemonStopConfirmCard.implicitHeight, host && host.height > 0 ? Math.max(180, host.height - 2 * Metrics.pageMargin) : daemonStopConfirmCard.implicitHeight);
        }

        onOpened: {
            root._stopSubmitted = false;
            daemonStopConfirmCard.forceActiveFocus();
        }
        onClosed: {
            root._stopSubmitted = false;
            if (root.visible && daemonSwitch.visible && daemonSwitch.enabled)
                daemonSwitch.forceActiveFocus(Qt.OtherFocusReason);
        }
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

        background: Item {}

        T.Overlay.modal: Rectangle {
            color: Theme.shade
        }

        contentItem: DialogCard {
            id: daemonStopConfirmCard

            objectName: "daemonStopConfirmCard"
            width: daemonStopConfirm.width
            title: PlasmaZonesI18n.i18n("Stop daemon?")
            // Names dynamic workspaces only where the build has them.
            text: root._workspacesAvailable ? PlasmaZonesI18n.i18n("Stopping the PlasmaZones daemon disables window snapping, tiling, scrolling and dynamic workspaces until you start it again.") : PlasmaZonesI18n.i18n("Stopping the PlasmaZones daemon disables window snapping, tiling and scrolling until you start it again.")
            acceptText: PlasmaZonesI18n.i18n("Stop daemon")
            rejectText: PlasmaZonesI18n.i18n("Cancel")
            defaultAnswer: "reject"
            onAccepted: {
                if (!daemonStopConfirm.opened || root._stopSubmitted)
                    return;
                root._stopSubmitted = true;
                daemonStopConfirm.close();
                if (root.headerObject)
                    root.headerObject.setEnabled(false);
            }
            onRejected: daemonStopConfirm.close()
        }
    }
}
