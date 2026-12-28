// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.phosphor.control as PhosphorUi
import Phosphor.Design as PhosphorDesign

// The window of the settings app. The chrome (sidebar, breadcrumbs, module
// header controls, the apply and discard footer, the notices of the modules)
// comes from PhosphorUi.SettingsAppWindow, over the ApplicationController that
// the modules register their pages into. This file holds only the app-neutral
// shell around it: the global search, the shortcut overlay, What is new, the
// simple or advanced mode, the window geometry, the page-step shortcuts and
// the page Reset and Discard.
PhosphorUi.SettingsAppWindow {
    id: window

    /// The host tier (Facet::SettingsHost): opens a search result and exposes
    /// ModuleHost (`host.modules`).
    required property QtObject host
    /// Aggregated release notes across installed modules (WhatsNew).
    required property QtObject whatsNew

    property bool _showShortcuts: false
    /// True while the global search dropdown is open: it suppresses the
    /// page-step shortcuts, so that the arrow keys and Enter drive the
    /// results list.
    property bool _searchOpen: false
    // Counts the dirtyPagesChanged of the controller, so that a binding over
    // controller.isPageOwnDirty() runs again (the page actions menu).
    property int _dirtyPagesRevision: 0
    // Whether the current page has something to reset. canResetPage()
    // notifies nothing: the revision re-runs the binding.
    readonly property bool _canResetCurrentPage: {
        void window._dirtyPagesRevision;
        return window.controller.canResetPage(window.controller.currentPageId);
    }
    // The guard of the page-step shortcuts and the history inputs.
    readonly property bool _navShortcutsEnabled: window.active && !whatsNewDialog.visible && !confirmDialogs.anyOpen && !window._showShortcuts && !window._searchOpen && !pageActionsMenu.visible

    // Called by the About page of the plasmazones module.
    function showWhatsNew(): void {
        whatsNewDialog.open();
    }

    // Called by the About page of the plasmazones module.
    function showToast(msg: string): void {
        window.showPassiveNotification(msg);
    }

    // Drill into the deepest non-collapsible ancestor of the current page so
    // the sidebar opens at the right level. Inline-collapsible ancestors stay
    // where they are: the sidebar expands them. Runs at start, when the page
    // changes from outside the sidebar (a deep link, a search result), and
    // after a mode change.
    function _drillIntoActivePage() {
        // The flat rail of the simple mode has no drill scopes.
        if (window.sidebar.flattenTree)
            return;
        // A plain array, so the active page can be appended below.
        const chain = Array.from(window.controller.parentChainFor(window.controller.currentPageId));
        // A drill parent with a page of its own is a scope as well as a page:
        // its row opens the page and drills in. Restore that scope, rather
        // than the one around it.
        const active = window.controller.registry.pageData(window.controller.currentPageId);
        if (active && active.id && active.isCollapsible !== true && active.hasQmlSource && window.controller.registry.childPagesData(active.id).length > 0)
            chain.push(active.id);
        for (let i = chain.length - 1; i >= 0; --i) {
            const entry = window.controller.registry.pageData(chain[i]);
            if (entry && entry.id && entry.isCollapsible !== true) {
                if (window.sidebar.currentParentId !== chain[i])
                    window.sidebar.drillInto(chain[i]);
                return;
            }
        }
        // No non-collapsible ancestor: the page is at the top level.
        if (window.sidebar.currentParentId !== "")
            window.sidebar.drillOut();
    }

    title: i18n("PlasmaZones Settings")
    // In grid units, so the window scales with the gridUnit of the user.
    width: Kirigami.Units.gridUnit * 60
    height: Kirigami.Units.gridUnit * 40
    // The close prompt offers Apply, Discard and Cancel.
    closePromptShowsApply: true
    // The message of the modules names what Save applies, such as a staged
    // profile.
    unsavedChangesMessage: window.controller.unsavedChangesMessage
    // The history inputs (Alt+Left, Alt+Right, the mouse buttons) follow the
    // guard of the page-step shortcuts.
    navigationShortcutsEnabled: window._navShortcutsEnabled

    // The global search in the header. It replaces the page filter of the
    // sidebar (`sidebar.searchEnabled: false` below).
    headerExtras: Component {
        GlobalSearchField {
            registry: window.controller.registry
            host: window.host
            // SettingsAppWindow paints the header band with the Header color
            // set, so the field matches the band it sits on.
            Kirigami.Theme.colorSet: Kirigami.Theme.Header
            Kirigami.Theme.inherit: false
            onSearchOpenChanged: window._searchOpen = searchOpen
            // A header delegate destroyed with the dropdown open must not
            // leave the page-step shortcuts off for the session.
            Component.onDestruction: window._searchOpen = false
            // The commands of the window. Their ids come from
            // addShellSearchEntries (app/shellsearch.cpp).
            onActionTriggered: actionId => {
                if (actionId === "show-shortcut-overlay")
                    window._showShortcuts = true;
            }
        }
    }

    // The breadcrumb row: the button of the shortcut overlay, and the page
    // actions (Reset the page to its defaults, Discard its unsaved changes).
    breadcrumbTrailing: Component {
        Row {
            spacing: 0

            // The "?" shortcut is invisible until you know it, so the overlay
            // has a permanent button too.
            ToolButton {
                icon.name: "input-keyboard"
                display: AbstractButton.IconOnly
                text: i18n("Keyboard shortcuts")
                Accessible.name: i18n("Keyboard shortcuts")
                ToolTip.visible: hovered
                ToolTip.delay: Kirigami.Units.toolTipDelay
                ToolTip.text: i18nc("@info:tooltip, ? is the keyboard shortcut", "Keyboard shortcuts (?)")
                onClicked: window._showShortcuts = !window._showShortcuts
            }

            ToolButton {
                id: pageActionsButton

                visible: window.controller.currentPageId.length > 0
                icon.name: "overflow-menu"
                display: AbstractButton.IconOnly
                text: i18n("Page actions")
                Accessible.name: i18n("Page actions")
                // The Menu lives at the window root, not inside this delegate.
                onClicked: pageActionsMenu.popup(pageActionsButton)
            }
        }
    }

    // A change of the mode (the footer switch, or a search result of the
    // other mode) opens the sidebar at the level of the page. UiMode in
    // main.cpp keeps the mode between runs.
    Connections {
        function onShowAdvancedChanged() {
            // Deferred: `sidebar.flattenTree` binds to the same property, and
            // nothing orders that binding against this handler.
            Qt.callLater(window._drillIntoActivePage);
        }

        target: window.controller.registry
    }

    // A page that opens from outside the sidebar (a deep link, a search
    // result) opens the sidebar at its level.
    Connections {
        function onCurrentPageIdChanged() {
            window._drillIntoActivePage();
            if (window.controller.currentPageId.endsWith(":about") && !whatsNewDialog.visible)
                window.whatsNew.refresh();
        }

        function onDirtyPagesChanged() {
            ++window._dirtyPagesRevision;
        }

        target: window.controller
    }

    onActiveChanged: {
        if (window.active && !whatsNewDialog.visible)
            window.whatsNew.refresh();
    }

    Component.onCompleted: {
        var geo = WindowGeometry.load();
        if (geo.width > 0 && geo.height > 0) {
            window.width = geo.width;
            window.height = geo.height;
        }
        if (geo.hasPosition) {
            window.x = geo.x;
            window.y = geo.y;
        }
        window._drillIntoActivePage();
    }

    // The onClosing of SettingsAppWindow asks about the unsaved changes. A
    // Connections adds to the closing signal and does not replace that
    // handler.
    Connections {
        function onClosing(close) {
            // Only a close that happens keeps the geometry, not one that the
            // prompt canceled.
            if (!close.accepted)
                return;

            WindowGeometry.save(window.x, window.y, window.width, window.height);
        }

        // A Save on close that failed keeps the window open. Say why, so the
        // user is not asked the same question again with no reason.
        function onApplyOnCloseFailed(dirtyPageIds, errors) {
            const titles = [];
            for (let i = 0; i < dirtyPageIds.length; ++i) {
                const path = window.controller.titlePathFor(dirtyPageIds[i]);
                if (path.length > 0)
                    titles.push(path);
                else if (dirtyPageIds[i])
                    titles.push(dirtyPageIds[i]);
            }
            // The error of a domain says more than the title of its page.
            if (errors && errors.length > 0)
                window.showToast(i18n("Save did not complete. %1", errors.join(". ")));
            else if (titles.length === 0)
                window.showToast(i18n("Save did not complete. Some pages still have unsaved changes."));
            else
                window.showToast(i18n("Save did not complete. Still unsaved on: %1", titles.join(", ")));
        }

        function onDiscardOnCloseFailed(errors) {
            // Shown before the deferred close, so the user sees it.
            const detail = (errors && errors.length > 0) ? errors.join(". ") : i18n("No details were reported.");
            window.showToast(i18n("Discard did not complete. %1", detail));
        }

        target: window
    }

    Shortcut {
        sequence: "Ctrl+PgUp"
        // A history input that a page holds (a text field) keeps these keys.
        enabled: window._navShortcutsEnabled && !window.historyInputHeld
        onActivated: window.controller.gotoPreviousPage()
    }

    Shortcut {
        sequence: "Ctrl+PgDown"
        enabled: window._navShortcutsEnabled && !window.historyInputHeld
        onActivated: window.controller.gotoNextPage()
    }

    Shortcut {
        sequence: "?"
        enabled: {
            if (whatsNewDialog.visible || confirmDialogs.anyOpen || pageActionsMenu.visible || window.historyInputHeld)
                return false;

            // `?` is a character in a text field: no overlay while one has
            // the focus. The Accessible.role check catches TextField and
            // TextArea, which report EditableText or PasswordText.
            var item = window.activeFocusItem;
            if (!item)
                return true;

            if (item instanceof TextInput || item instanceof TextEdit)
                return false;

            var role = item.Accessible.role;
            if (role === Accessible.EditableText || role === Accessible.PasswordText)
                return false;

            return true;
        }
        onActivated: window._showShortcuts = !window._showShortcuts
    }

    Menu {
        id: pageActionsMenu

        MenuItem {
            text: i18n("Reset page to defaults")
            Accessible.name: text
            icon.name: "document-revert"
            // Only on a page that has something to reset. canResetPage()
            // notifies nothing: the revision re-runs the binding.
            visible: window._canResetCurrentPage
            height: visible ? implicitHeight : 0
            // Disabled too, so that the keys of the menu skip it.
            enabled: window._canResetCurrentPage && !window.controller.applying && !window.controller.discarding
            onTriggered: confirmDialogs.resetPage.open()
        }

        MenuItem {
            text: i18n("Discard changes on this page")
            Accessible.name: text
            icon.name: "edit-undo"
            // isPageOwnDirty() notifies nothing: the revision re-runs the
            // binding on each dirtyPagesChanged of the controller.
            enabled: {
                void window._dirtyPagesRevision;
                return !window.controller.applying && !window.controller.discarding && window.controller.isPageOwnDirty(window.controller.currentPageId);
            }
            onTriggered: confirmDialogs.discardPage.open()
        }
    }

    ConfirmDialogs {
        id: confirmDialogs

        controller: window.controller
    }

    KeyboardShortcutOverlay {
        parent: window.contentItem
        modules: window.host.modules
        shown: window._showShortcuts
        onShownChanged: {
            if (shown && window.host.modules)
                window.host.modules.refreshShortcutReferences();
        }
        onDismiss: window._showShortcuts = false
    }

    WhatsNewDialog {
        id: whatsNewDialog

        whatsNew: window.whatsNew
    }

    Component {
        id: unseenAboutBadge

        PhosphorDesign.Badge {
            readonly property string _pageId: (parent !== null && parent.modelData !== undefined && parent.modelData !== null && parent.modelData.pageId) ? parent.modelData.pageId : ""
            readonly property int _colon: _pageId.indexOf(":")
            readonly property bool isAbout: _colon > 0 && _pageId.slice(_colon + 1) === "about"
            readonly property string _moduleId: isAbout ? _pageId.slice(0, _colon) : ""

            visible: isAbout && window.whatsNew.hasUnseen && window.whatsNew.isModuleUnseen(_moduleId)
            shown: visible
            implicitWidth: visible ? PhosphorDesign.Metrics.space8 : 0
            implicitHeight: visible ? PhosphorDesign.Metrics.space8 : 0
            Accessible.role: Accessible.StaticText
            Accessible.name: i18n("Unseen release notes")
        }
    }

    QtObject {
        id: flatTitleLabelsObject

        readonly property string windowAppearance: i18n("Appearance")
    }

    sidebar.searchEnabled: false
    // A row whose page, or a page under it, has unsaved changes shows a badge.
    // This includes the hidden pages that a row of the simple mode stands for.
    sidebar.dirtyBadges: true
    sidebar.trailingDelegate: window.whatsNew.hasUnseen ? unseenAboutBadge : null
    sidebar.flattenTree: !window.controller.registry.showAdvanced
    sidebar.flatTitleOverrides: ({
            "placement:window-appearance": flatTitleLabelsObject.windowAppearance
        })

    // The switch of the simple and the advanced mode, at the foot of the
    // sidebar.
    sidebar.footerContent: Component {
        Item {
            id: advancedModeFooter

            property bool compact: false

            readonly property string modeLabel: window.controller.registry.showAdvanced ? i18n("Advanced") : i18n("Simple")

            implicitHeight: advancedModeRow.implicitHeight + Kirigami.Units.largeSpacing * 2

            RowLayout {
                id: advancedModeRow

                anchors.fill: parent
                anchors.leftMargin: advancedModeFooter.compact ? Kirigami.Units.smallSpacing : Kirigami.Units.largeSpacing
                anchors.rightMargin: advancedModeFooter.compact ? Kirigami.Units.smallSpacing : Kirigami.Units.largeSpacing
                anchors.topMargin: Kirigami.Units.largeSpacing
                anchors.bottomMargin: Kirigami.Units.largeSpacing
                spacing: advancedModeFooter.compact ? 0 : Kirigami.Units.smallSpacing

                Item {
                    visible: advancedModeFooter.compact
                    Layout.fillWidth: true
                }

                Label {
                    visible: !advancedModeFooter.compact
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    text: advancedModeFooter.modeLabel
                    elide: Text.ElideRight
                }

                PhosphorUi.SettingsSwitch {
                    Layout.alignment: Qt.AlignVCenter
                    checked: window.controller.registry.showAdvanced
                    accessibleName: i18n("Toggle advanced settings")
                    onToggled: function (newValue) {
                        window.controller.registry.showAdvanced = newValue;
                    }

                    HoverHandler {
                        id: advancedModeHover
                    }

                    ToolTip.text: advancedModeFooter.modeLabel
                    ToolTip.visible: advancedModeFooter.compact && advancedModeHover.hovered
                    ToolTip.delay: Kirigami.Units.toolTipDelay
                }

                Item {
                    visible: advancedModeFooter.compact
                    Layout.fillWidth: true
                }
            }
        }
    }
}
