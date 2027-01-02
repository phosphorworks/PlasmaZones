// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style
import org.plasmazones.controlmodule

/**
 * The Focused animation row of the plasmazones module, in the Focused card of
 * the page Transitions of the placement module (extension
 * "focusedMode", at the extension point "focused-event"). The KWin effect
 * reads it to pick when the Focused animation plays, and on which part of the
 * window. The card of the event is the group, so the section has none of its own.
 */
Column {
    id: root

    /// The FocusedModeDomain of the section.
    required property QtObject domain

    readonly property var _options: root.domain && root.domain.options ? root.domain.options : []
    readonly property string _storedMode: root.domain && root.domain.values ? String(root.domain.values.focusedMode ?? "") : ""

    function _modeIndexFor(value: string): int {
        const list = root._options;
        if (!list)
            return -1;
        for (let i = 0; i < list.length; ++i) {
            if (list[i] && String(list[i].value ?? "") === value)
                return i;
        }
        return -1;
    }

    objectName: "focusedModeSection"

    SettingRow {
        id: focusedModeRow

        // The host scopes the anchors of a section with the id of its module.
        readonly property string searchAnchor: "plasmazones:animationFocusedMode"
        property Item _anchorRegistry: null

        function _registerSearchAnchor(): void {
            if (focusedModeRow._anchorRegistry !== null)
                return;
            for (let p = focusedModeRow.parent; p; p = p.parent) {
                if (typeof p.registerSearchAnchor === "function") {
                    p.registerSearchAnchor(focusedModeRow.searchAnchor, focusedModeRow);
                    focusedModeRow._anchorRegistry = p;
                    return;
                }
            }
        }

        function _unregisterSearchAnchor(): void {
            if (focusedModeRow._anchorRegistry !== null && typeof focusedModeRow._anchorRegistry.unregisterSearchAnchor === "function")
                focusedModeRow._anchorRegistry.unregisterSearchAnchor(focusedModeRow.searchAnchor, focusedModeRow);
            focusedModeRow._anchorRegistry = null;
        }

        objectName: "rowAnimationFocusedMode"
        text: PlasmaZonesI18n.i18n("Focused animation")

        Component.onCompleted: Qt.callLater(focusedModeRow._registerSearchAnchor)
        Component.onDestruction: focusedModeRow._unregisterSearchAnchor()

        Style.ComboBox {
            id: focusedModeCombo

            objectName: "focusedModeCombo"
            width: 280
            Accessible.name: PlasmaZonesI18n.i18n("Focused animation")
            model: root._options.map(o => String(o.text ?? ""))

            Binding {
                target: focusedModeCombo
                property: "currentIndex"
                value: root._modeIndexFor(root._storedMode)
                when: !focusedModeCombo.popup.visible
                restoreMode: Binding.RestoreNone
            }

            Binding {
                target: focusedModeCombo.popup
                property: "width"
                value: Math.max(focusedModeCombo.width, 300)
                restoreMode: Binding.RestoreNone
            }

            Binding {
                target: focusedModeCombo.popup
                property: "x"
                value: focusedModeCombo.width - focusedModeCombo.popup.width
                restoreMode: Binding.RestoreNone
            }

            Binding {
                target: focusedModeCombo.popup
                property: "leftMargin"
                value: Metrics.space8
                restoreMode: Binding.RestoreNone
            }

            Binding {
                target: focusedModeCombo.popup
                property: "rightMargin"
                value: Metrics.space8
                restoreMode: Binding.RestoreNone
            }

            onModelChanged: {
                if (!popup.visible)
                    currentIndex = root._modeIndexFor(root._storedMode);
            }

            // The combo box changed currentIndex before activated(). A value that
            // the domain does not take puts the shown value back.
            onActivated: idx => {
                if (!root.domain || idx < 0 || idx >= root._options.length) {
                    currentIndex = root._modeIndexFor(root._storedMode);
                    return;
                }
                const picked = String(root._options[idx].value ?? "");
                root.domain.setValue("focusedMode", picked);
                if (root._storedMode !== picked)
                    currentIndex = root._modeIndexFor(root._storedMode);
            }
        }
    }
}
