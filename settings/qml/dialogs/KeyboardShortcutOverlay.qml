// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.phosphor.animation

/**
 * Full-screen modal overlay listing keyboard shortcuts.
 *
 * Toggled by the parent window's `_showShortcuts` flag (consumers
 * bind `shown: window._showShortcuts` and the overlay calls back
 * `onDismiss` to flip it false). The whole surface fades in/out via
 * `widget.fadeIn` / `widget.fadeOut` over Kirigami.Units.longDuration.
 *
 * Anchored relative to whatever `parent` is assigned — typical wiring
 * is `parent: window.contentItem` so the overlay covers the entire
 * window including the sidebar + footer.
 */
Rectangle {
    id: root

    /// Drives visibility + animation direction. Consumers bind this to
    /// their window-scope toggle.
    property bool shown: false
    /// The chords of the global shortcuts (ShortcutReference):
    /// `openSettingsShortcut`, `openEditorShortcut` and
    /// `toggleCheatsheetShortcut`. It only reads them.
    required property QtObject shortcuts
    // The scrim is plain black so it darkens on every theme — 0.4 alpha,
    // matching InputCapture's capture scrim.
    readonly property color overlayBg: Qt.rgba(0, 0, 0, 0.4)

    /// Hoisted shortcuts model — the previous shape declared the array
    /// inline as the Repeater's `model:` binding, so every binding
    /// re-evaluation of any nested expression rebuilt the entire
    /// model array. Moving it to a `readonly property` keeps the
    /// array stable across binding re-evals and only rebuilds it
    /// when the dependent inputs (the openSettings / openEditor
    /// shortcut strings, language change re-running i18n()) actually
    /// change.
    ///
    /// The `shortcuts` reads use optional chaining: during creation the
    /// binding can evaluate before the required property is assigned, and a
    /// plain member read threw a TypeError on that first pass. The defaults
    /// come from ShortcutReference, so an empty chord is one that the user
    /// cleared, and the overlay says that it is unassigned.
    readonly property var shortcutsModel: [
        {
            "key": root.shortcuts?.openSettingsShortcut || i18nc("@info:shortcut no key is assigned", "Unassigned"),
            "action": i18n("Open PlasmaZones Settings")
        },
        {
            "key": root.shortcuts?.openEditorShortcut || i18nc("@info:shortcut no key is assigned", "Unassigned"),
            "action": i18n("Open Zone Editor")
        },
        {
            "key": root.shortcuts?.toggleCheatsheetShortcut || i18nc("@info:shortcut no key is assigned", "Unassigned"),
            "action": i18n("Open Shortcut Cheatsheet")
        },
        {
            "key": "Ctrl+PgUp",
            "action": i18n("Previous page")
        },
        {
            "key": "Ctrl+PgDown",
            "action": i18n("Next page")
        },
        {
            "key": "Alt+Left",
            "action": i18n("Back")
        },
        {
            "key": "Alt+Right",
            "action": i18n("Forward")
        },
        {
            "key": "?",
            "action": i18n("Toggle this overlay")
        }
    ]

    /// Fired when the user dismisses the overlay (Esc key, background
    /// click). Consumers flip their toggle false.
    signal dismiss

    anchors.fill: parent
    color: root.overlayBg
    visible: opacity > 0
    opacity: root.shown ? 1 : 0
    z: 200
    Keys.onEscapePressed: root.dismiss()
    focus: root.shown

    MouseArea {
        anchors.fill: parent
        onClicked: root.dismiss()
    }

    Rectangle {
        id: dialogCard

        // Shades used multiple times below — extracted once to readonly
        // properties so a future theme tweak only touches one place (E32
        // follow-up). Declared HERE, inside the View-pinned dialog, so they
        // resolve from the View color set the dialog paints with; at root
        // scope they silently computed from the scrim's inherited Window set.
        readonly property color subtleBorder: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)
        readonly property color keyChipBg: Kirigami.Theme.alternateBackgroundColor

        anchors.centerIn: parent
        width: Math.min(parent.width * 0.6, Kirigami.Units.gridUnit * 30)
        height: shortcutContent.implicitHeight + Kirigami.Units.largeSpacing * 3
        radius: Kirigami.Units.smallSpacing * 2
        Kirigami.Theme.colorSet: Kirigami.Theme.View
        Kirigami.Theme.inherit: false
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: dialogCard.subtleBorder

        // Swallow clicks inside the dialog body so curious clicks on key
        // chips or labels don't bubble through to the background MouseArea
        // and dismiss the overlay. Only true background clicks + Esc
        // should dismiss.
        MouseArea {
            anchors.fill: parent
            onClicked: {}
        }

        ColumnLayout {
            id: shortcutContent

            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing * 1.5
            spacing: Kirigami.Units.largeSpacing

            Kirigami.Heading {
                text: i18n("Keyboard Shortcuts")
                level: 2
                Layout.alignment: Qt.AlignHCenter
            }

            Kirigami.Separator {
                Layout.fillWidth: true
            }

            Repeater {
                // The two global shortcuts (Open Settings, Open Editor)
                // are user-rebindable in Settings. Read
                // the live values so the overlay stays truthful after
                // the user remaps them. Ctrl+PgUp/Down and "?" are
                // local to this window (not user-configurable), so
                // their literals stay inline. Falls back to the
                // legacy default only if the setting is empty.
                //
                // Backing array hoisted to `root.shortcutsModel` so a
                // language change rebuilds the model exactly once
                // (vs. once per binding re-eval previously).
                model: root.shortcutsModel

                delegate: RowLayout {
                    // Required `modelData` declaration — Qt 6.5+ deprecates the
                    // contextual `modelData` injected automatically by Repeater;
                    // QML_REQUIRES_REGISTRATION builds emit a warning unless
                    // the delegate consumes it through a required property.
                    required property var modelData

                    Layout.fillWidth: true

                    Label {
                        text: modelData.action
                        Layout.fillWidth: true
                        opacity: 0.7
                    }

                    Rectangle {
                        implicitWidth: keyLabel.implicitWidth + Kirigami.Units.largeSpacing
                        implicitHeight: keyLabel.implicitHeight + Kirigami.Units.smallSpacing
                        radius: Kirigami.Units.smallSpacing / 2
                        color: dialogCard.keyChipBg
                        border.width: 1
                        border.color: dialogCard.subtleBorder

                        Label {
                            id: keyLabel

                            anchors.centerIn: parent
                            text: modelData.key
                            font.pointSize: Kirigami.Theme.smallFont.pointSize
                        }
                    }
                }
            }

            Kirigami.Separator {
                Layout.fillWidth: true
            }

            Label {
                text: i18n("Press ? or Escape to close")
                opacity: 0.4
                Layout.alignment: Qt.AlignHCenter
                font.pointSize: Kirigami.Theme.smallFont.pointSize
            }
        }
    }

    Behavior on opacity {
        // Kirigami.Units.longDuration ≈ 250ms on the default profile;
        // scales with the user's animation-speed preference (and
        // honors "reduce motion" by going to 0). Was a hardcoded
        // 200ms that ignored both.
        PhosphorMotionAnimation {
            profile: root.shown ? "widget.fadeIn" : "widget.fadeOut"
            durationOverride: Kirigami.Units.longDuration
        }
    }
}
