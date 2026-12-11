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

    type: Kirigami.MessageType.Warning
    text: PlasmaZonesI18n.i18n("Dynamic workspaces need KWin to switch virtual desktops independently on each monitor. PlasmaZones can turn on KWin's per-output virtual desktops setting when you save. It never turns the setting back off.")
    visible: root.domain.shown

    actions: [
        Kirigami.Action {
            text: PlasmaZonesI18n.i18n("Turn On KWin Setting")
            icon.name: "dialog-ok-apply"
            onTriggered: root.domain.consent()
        }
    ]
}
