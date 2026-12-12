// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.phosphor.control as PhosphorUi
import org.kde.kirigami as Kirigami

// The confirmation prompts of the window: the page Reset and Discard, and the
// stop of the daemon. Each one is a two-choice "are you sure" over a
// destructive action, declared at the window root so the page-nav shortcut
// guard can see whether any is open.
//
// Hosted as a non-visual holder. Kirigami.PromptDialog is a Popup, which
// resolves the window overlay for itself, so parking the set inside this Item
// does not change where they render.
Item {
    id: root

    /// The ApplicationController of the window: the current page, and its
    /// Reset and Discard (resetCurrentPage, discardCurrentPage).
    required property PhosphorUi.ApplicationController controller
    /// The daemon switch (DaemonController).
    required property QtObject daemon
    /// Whether the build has dynamic workspaces, which the stop prompt names.
    required property bool workspacesAvailable

    property alias resetPage: resetPageConfirmDialog
    property alias discardPage: discardPageConfirmDialog
    property alias daemonStop: daemonStopConfirm

    readonly property bool anyOpen: resetPageConfirmDialog.visible || discardPageConfirmDialog.visible || daemonStopConfirm.visible

    // True when the current page stands in for its whole feature area, as a
    // condensed simple page does. Its Reset and Discard then also reach the
    // pages of the area that are hidden now. Set when a prompt opens.
    property bool _coversArea: false

    function _pageCoversArea(): bool {
        const page = root.controller.registry.controller(root.controller.currentPageId);
        return page !== null && typeof page.coversItsGroup === "function" && page.coversItsGroup();
    }

    // A prompt names the page that was current when it opened. A deep link
    // of a second launch can change the page while a prompt is open, so the
    // prompt closes instead of acting on another page.
    Connections {
        function onCurrentPageIdChanged() {
            resetPageConfirmDialog.close();
            discardPageConfirmDialog.close();
        }

        target: root.controller
    }

    Kirigami.PromptDialog {
        id: resetPageConfirmDialog

        onAboutToShow: root._coversArea = root._pageCoversArea()

        title: i18n("Reset Page to Defaults")
        subtitle: root._coversArea ? i18n("Reset the settings of this feature area to their default values, including the settings on pages that are hidden now? You can still review the result and Save or Discard afterwards.") : i18n("Reset the settings on this page to their default values? You can still review the result and Save or Discard afterwards.")
        standardButtons: Kirigami.Dialog.NoButton
        customFooterActions: [
            Kirigami.Action {
                text: i18n("Reset Page")
                icon.name: "document-revert"
                onTriggered: {
                    resetPageConfirmDialog.close();
                    // Every domain of the current page, staged for Save or
                    // Discard.
                    root.controller.resetCurrentPage();
                }
            },
            Kirigami.Action {
                text: i18n("Cancel")
                icon.name: "dialog-cancel"
                onTriggered: resetPageConfirmDialog.close()
            }
        ]
    }

    // Per-page Discard: reverts the unsaved edits of the current page to the
    // saved values, and keeps the changes of the other pages.
    Kirigami.PromptDialog {
        id: discardPageConfirmDialog

        onAboutToShow: root._coversArea = root._pageCoversArea()

        title: i18n("Discard Page Changes")
        subtitle: root._coversArea ? i18n("Discarding here also drops the unsaved changes on the other pages in this feature area, including any that are hidden right now. Changes elsewhere are kept.") : i18n("Discard the unsaved changes on this page? Changes on other pages are kept.")
        standardButtons: Kirigami.Dialog.NoButton
        customFooterActions: [
            Kirigami.Action {
                text: i18n("Discard")
                icon.name: "edit-undo"
                onTriggered: {
                    discardPageConfirmDialog.close();
                    // The page and the sections that modules add to it.
                    root.controller.discardCurrentPage();
                }
            },
            Kirigami.Action {
                text: i18n("Cancel")
                icon.name: "dialog-cancel"
                onTriggered: discardPageConfirmDialog.close()
            }
        ]
    }

    // Confirm before stopping the daemon from the header toggle. Declared at the
    // window root (not in the headerTrailing Component) so the page-nav shortcut
    // guard `_navShortcutsEnabled` can read its `visible` state; the header
    // SettingsSwitch opens it via outer-scope reference.
    Kirigami.PromptDialog {
        id: daemonStopConfirm

        title: i18n("Stop daemon?")
        // Names dynamic workspaces only where the build has them.
        subtitle: root.workspacesAvailable ? i18n("Stopping the PlasmaZones daemon disables window snapping, tiling, scrolling and dynamic workspaces until you start it again.") : i18n("Stopping the PlasmaZones daemon disables window snapping, tiling and scrolling until you start it again.")
        standardButtons: Kirigami.Dialog.Cancel
        customFooterActions: [
            Kirigami.Action {
                text: i18n("Stop daemon")
                icon.name: "system-shutdown"
                onTriggered: {
                    root.daemon.setEnabled(false);
                    daemonStopConfirm.close();
                }
            }
        ]
    }
}
