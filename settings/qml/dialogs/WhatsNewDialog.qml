// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import Phosphor.Design as PhosphorDesign

// Release notes dialog, opened from the About page.
//
// Hosts the shared Phosphor.Design.ReleaseNotes view inside a DialogCard.
// Escape clears non-empty SearchField text first, then closes via DialogCard
// (or FocusScope if a focused child hid itself).
Popup {
    id: root

    required property QtObject whatsNew

    readonly property real _hostWidth: Overlay.overlay ? Overlay.overlay.width : (parent ? parent.width : 600)
    readonly property real _hostHeight: Overlay.overlay ? Overlay.overlay.height : (parent ? parent.height : 640)
    readonly property real _maxHeight: Math.max(0, root._hostHeight - 2 * PhosphorDesign.Metrics.space16)
    readonly property real _cardChromeHeight: 2 * PhosphorDesign.Metrics.space20 + PhosphorDesign.Metrics.lineHeading + 2 * PhosphorDesign.Metrics.gapLoose + PhosphorDesign.Metrics.controlHeight
    readonly property real _availableBodyHeight: Math.max(0, root._maxHeight - root._cardChromeHeight)

    anchors.centerIn: Overlay.overlay
    width: Math.max(0, Math.min(600, root._hostWidth - 2 * PhosphorDesign.Metrics.space16))
    height: Math.min(card.implicitHeight, root._maxHeight)
    clip: true
    modal: true
    dim: true
    focus: true
    padding: 0
    margins: 0
    closePolicy: Popup.CloseOnPressOutside

    onAboutToShow: {
        releaseNotes.query = "";
        releaseNotes.kind = "";
        root.whatsNew.prepareForOpen();
    }
    onOpened: card.forceActiveFocus()

    background: Item {}
    Overlay.modal: Rectangle {
        color: PhosphorDesign.Theme.shade
    }

    FocusScope {
        id: focusScope

        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: event => {
            event.accepted = true;
            root.close();
        }

        // Absorb pointer presses on the card so clicks on labels or margins never
        // fall through or dismiss the popup.
        MouseArea {
            anchors.fill: card
            acceptedButtons: Qt.AllButtons
        }

        PhosphorDesign.DialogCard {
            id: card

            objectName: "whatsNewCard"
            width: focusScope.width
            height: Math.min(card.implicitHeight, root.availableHeight)
            clip: true
            title: i18n("What is new")
            acceptText: i18n("Close")
            rejectText: ""
            defaultAnswer: "accept"
            onAccepted: root.close()
            onRejected: root.close()

            PhosphorDesign.ReleaseNotes {
                id: releaseNotes

                objectName: "whatsNewReleaseNotes"
                width: parent.width
                height: failed ? Math.min(root._availableBodyHeight, Math.max(PhosphorDesign.Metrics.listRowHeight, 2 * PhosphorDesign.Metrics.lineBody + 2 * PhosphorDesign.Metrics.space12)) : Math.min(420, root._availableBodyHeight)
                clip: true
                releases: root.whatsNew.releases
                failed: root.whatsNew.failed
                onIssueActivated: (number, name) => root.whatsNew.openIssue(number, name)
                // Keep Return/Enter inside SearchField from closing the dialog.
                // Issue links handle Return/Enter on themselves before propagation.
                Keys.onReturnPressed: event => {
                    event.accepted = true;
                }
                Keys.onEnterPressed: event => {
                    event.accepted = true;
                }
            }
        }
    }
}
