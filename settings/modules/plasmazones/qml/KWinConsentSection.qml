// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.kde.kirigami as Kirigami
import org.plasmazones.controlmodule

/**
 * The KWin consent message of the plasmazones module on the workspace
 * behavior page of the placement module (extension "workspacesKWinConsent").
 * It shows while dynamic workspaces are on, KWin's per-output virtual
 * desktops setting is off and no consent to turn it on is staged
 * (KWinConsentDomain::shown). The consent is saved with the other settings,
 * and the daemon then turns the KWin setting on.
 */
Kirigami.InlineMessage {
    id: root

    /// The KWinConsentDomain of the section.
    required property QtObject domain
    /// Read by the ExtensionFrame of phosphor-control: while false, the frame
    /// hides with its caption, so no empty "From PlasmaZones" stays on the
    /// page.
    readonly property bool sectionShown: root.domain !== null && root.domain.shown

    // InlineMessage is hidden by default. The frame hides the section while
    // sectionShown is false.
    visible: true
    type: Kirigami.MessageType.Warning
    text: PlasmaZonesI18n.i18n("Dynamic workspaces need KWin to switch virtual desktops independently on each monitor. PlasmaZones can turn on KWin's per-output virtual desktops setting when you save. It never turns the setting back off.")

    actions: [
        Kirigami.Action {
            text: PlasmaZonesI18n.i18n("Turn On KWin Setting")
            icon.name: "dialog-ok-apply"
            onTriggered: root.domain.consent()
        }
    ]
}
