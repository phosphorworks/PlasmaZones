// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Window APPEARANCE events (a window materializing or dissolving: open, close,
// minimize, focus). The window MOVEMENT events (move/resize/snap/...) live on
// the Motion → Windows page under their own window.movement parent.
//
// "All Windows" is the real window.appearance cascade parent (osd/popup
// pattern): its shader + timing apply to the four leaves by inheritance, an
// individual event override shadows it, and clearing a child re-inherits. It
// does NOT reach the movement leaves (those hang off window.movement).
//
// Card list is viewport-virtualized by AnimationEventCardList.
//
// The Focused card also holds the Focused animation row: a PlasmaZones host
// setting (HostSettings) that the KWin effect reads to pick when the Focused
// animation plays and on which part of the window. It is the entry of
// animationsWindowsPageEntries(), so it binds through `controller.values`,
// and the dirty state, Reset and Discard of this page cover it.
AnimationEventCardList {
    id: windowsPage

    // The anchor of the Focused animation row. The Focused entry gives it to
    // the card's placeholder, the row registers it for search, and the combo
    // binds the key of that anchor.
    readonly property string focusedModeAnchor: "animationFocusedMode"

    Accessible.name: i18n("Window appearance animation events")
    headerText: i18n("Animations for windows opening and closing. “All Windows” is the default. Each event can override it.")
    eventModel: [
        {
            "eventPath": "window.appearance",
            "eventLabel": i18n("All Windows"),
            "isParentNode": true
        },
        {
            "eventPath": "window.appearance.open",
            "eventLabel": i18n("Opened"),
            "isParentNode": false
        },
        {
            "eventPath": "window.appearance.close",
            "eventLabel": i18n("Closed"),
            "isParentNode": false
        },
        {
            "eventPath": "window.appearance.minimize",
            "eventLabel": i18n("Minimized"),
            "isParentNode": false
        },
        {
            "eventPath": "window.appearance.focus",
            "eventLabel": i18n("Focused"),
            "isParentNode": false,
            "extraComponent": focusedModeRow,
            "extraAnchors": [windowsPage.focusedModeAnchor]
        }
    ]

    Component {
        id: focusedModeRow

        SettingsRow {
            title: i18n("Focused animation")
            searchAnchor: windowsPage.focusedModeAnchor
            description: i18n("Choose when the Focused animation plays, and on which part of the window.")

            ConfigComboBox {
                Accessible.name: i18n("Focused animation")
                controller: windowsPage.controller
                anchor: windowsPage.focusedModeAnchor
            }
        }
    }
}
