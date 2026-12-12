// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.phosphor.control
import org.plasmazones.controlmodule

/**
 * The Focused animation row of the plasmazones module, in the Focused card of
 * the Windows animations page of the placement module (extension
 * "focusedMode", at the extension point "focused-event"). The KWin effect
 * reads it to pick when the Focused animation plays, and on which part of the
 * window.
 */
SettingsRow {
    id: root

    /// The FocusedModeDomain of the section.
    required property QtObject domain

    title: PlasmaZonesI18n.i18n("Focused animation")
    description: PlasmaZonesI18n.i18n("Choose when the Focused animation plays, and on which part of the window.")
    // The host scopes the anchors of a section with the id of its module.
    searchAnchor: "plasmazones:animationFocusedMode"

    WideComboBox {
        Accessible.name: PlasmaZonesI18n.i18n("Focused animation")
        textRole: "text"
        valueRole: "value"
        model: root.domain.options
        storedValue: root.domain.values.focusedMode
        // The combo box changed currentIndex before activated(). A value that
        // the domain does not take puts the shown value back.
        onActivated: {
            root.domain.setValue("focusedMode", currentValue);
            if (root.domain.values.focusedMode !== currentValue)
                revertToStoredValue();
        }
    }
}
