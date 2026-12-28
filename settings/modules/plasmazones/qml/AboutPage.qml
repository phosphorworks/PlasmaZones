// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.phosphor.control
import org.plasmazones.controlmodule
import Phosphor.Design as PhosphorDesign

// The About page of the plasmazones module. AboutPageShell shows the
// standard parts (the icon, the name, the version, the description, the
// license and the homepage). The Links and Credits cards of PlasmaZones go
// in the extras slot of the shell.
AboutPageShell {
    id: root

    // The window that shows the page. It is the host's window, which may
    // offer showWhatsNew() and showToast(). Null until the page is in a window.
    readonly property Window hostWindow: root.Window.window
    // The AboutPageController of the page, which PageHost sets. It gives the
    // version of PlasmaZones, which the host program's version may not be.
    // PageHost can set it to null later, when the registry drops it.
    required property QtObject controller
    // The application, which PageHost gives every page that it loads.
    required property ApplicationController settingsApp
    readonly property string _version: root.controller ? root.controller.version : ""
    readonly property bool _hasUnseen: root.hostWindow !== null && root.hostWindow.whatsNew !== undefined && root.hostWindow.whatsNew !== null && root.hostWindow.whatsNew.hasUnseen && (typeof root.hostWindow.whatsNew.isModuleUnseen !== "function" || root.hostWindow.whatsNew.isModuleUnseen("plasmazones"))

    appName: PlasmaZonesI18n.i18n("PlasmaZones")
    appIcon: "org.phosphor_works.PlasmaZones"
    appVersion: root._version.length > 0 ? PlasmaZonesI18n.i18n("Version %1", root._version) : PlasmaZonesI18n.i18n("Version unknown")
    description: PlasmaZonesI18n.i18n("Window snapping, tiling and scrolling for Wayland compositors. Snap windows into zones you draw, let an algorithm tile them for you, or scroll them along an endless strip. Every monitor picks its own mode.")
    // This text is not translated. A copyright notice is a legal attribution,
    // not UI prose.
    copyright: "© 2026 Phosphor Works Team"
    license: PlasmaZonesI18n.i18n("PlasmaZones is free software licensed under the GNU General Public License version 3 or later (GPL-3.0-or-later).")
    homepageUrl: "https://github.com/phosphorworks/PlasmaZones"
    // ── Extras: Links / Credits cards rendered below the homepage URL ──
    extraContent: [
        SettingsCard {
            Layout.fillWidth: true
            headerText: PlasmaZonesI18n.i18n("Links")

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                LinkButton {
                    linkText: PlasmaZonesI18n.i18n("GitHub Repository")
                    linkIcon: "vcs-branch"
                    url: "https://github.com/phosphorworks/PlasmaZones"
                }

                LinkButton {
                    linkText: PlasmaZonesI18n.i18n("Report a Bug")
                    linkIcon: "tools-report-bug"
                    url: "https://github.com/phosphorworks/PlasmaZones/issues/new"
                }

                LinkButton {
                    linkText: PlasmaZonesI18n.i18n("Discord Community")
                    linkIcon: "im-user"
                    url: "https://discord.gg/9CQzAptdJ5"
                }

                LinkButton {
                    linkText: PlasmaZonesI18n.i18n("Documentation")
                    linkIcon: "documentation"
                    url: "https://phosphor-works.org/plasmazones/"
                }

                LinkButton {
                    linkText: PlasmaZonesI18n.i18n("Releases")
                    linkIcon: "package-available"
                    url: "https://github.com/phosphorworks/PlasmaZones/releases"
                }

                Button {
                    Layout.fillWidth: true
                    flat: true
                    horizontalPadding: Kirigami.Units.largeSpacing
                    Accessible.name: PlasmaZonesI18n.i18nc("@action:button opens the release history", "What is new")
                    Accessible.description: root._hasUnseen ? PlasmaZonesI18n.i18n("Unseen release notes") : ""
                    // The host window keeps the What is new dialog. A window
                    // without it shows no button.
                    visible: root.hostWindow !== null && typeof root.hostWindow.showWhatsNew === "function"
                    onClicked: root.hostWindow.showWhatsNew()

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing

                        Kirigami.Icon {
                            source: "documentinfo"
                            Layout.preferredWidth: Kirigami.Units.iconSizes.small
                            Layout.preferredHeight: Kirigami.Units.iconSizes.small
                        }

                        Label {
                            text: PlasmaZonesI18n.i18nc("@action:button opens the release history", "What is new")
                            Layout.fillWidth: true
                            // Elide rather than wrap. This label is a button's
                            // contentItem, so wrapping would grow the button
                            // instead of fitting the text to it.
                            elide: Text.ElideRight
                            color: Kirigami.Theme.linkColor
                        }

                        PhosphorDesign.Badge {
                            objectName: "whatsNewUnseenBadge"
                            Layout.alignment: Qt.AlignVCenter
                            visible: root._hasUnseen
                            shown: root._hasUnseen
                            Accessible.ignored: true
                        }

                        Kirigami.Icon {
                            source: "arrow-right"
                            Layout.preferredWidth: Kirigami.Units.iconSizes.small
                            Layout.preferredHeight: Kirigami.Units.iconSizes.small
                            opacity: 0.5
                        }
                    }
                }
            }
        },
        SettingsCard {
            Layout.fillWidth: true
            headerText: PlasmaZonesI18n.i18n("Credits")

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                // All three wrap. SettingsCard puts its contentItem inside a
                // `clip: true` item and binds the content width to the card.
                // So a Label that does not wrap is truncated mid-word rather
                // than merely overflowing. Layout.preferredWidth: 0 is paired with
                // wrapMode the way AboutPageShell documents. Here the card sets
                // the content width itself, so the pair is not necessary. It
                // keeps this content correct in a host without that width.
                Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    text: PlasmaZonesI18n.i18n("Created by the Phosphor Works Team")
                    font.weight: Font.DemiBold
                    wrapMode: Text.WordWrap
                }

                Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    text: PlasmaZonesI18n.i18n("Snapping is inspired by FancyZones and scrolling by the niri compositor.")
                    opacity: 0.7
                    wrapMode: Text.WordWrap
                }

                Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    text: PlasmaZonesI18n.i18n("Built with Qt, KDE Frameworks, and Kirigami.")
                    opacity: 0.7
                    wrapMode: Text.WordWrap
                }
            }
        }
    ]

    component LinkButton: Button {
        id: linkButton

        required property string linkText
        required property string linkIcon
        required property string url

        Layout.fillWidth: true
        flat: true
        horizontalPadding: Kirigami.Units.largeSpacing
        Accessible.name: linkText
        Accessible.role: Accessible.Link
        Accessible.description: PlasmaZonesI18n.i18n("Opens %1 in a web browser", url)
        // Open only web addresses. Another user of LinkButton can give it
        // an address from the user, which could otherwise open a local
        // file:// address or another scheme.
        onClicked: {
            const u = linkButton.url;
            if (u.startsWith("https://") || u.startsWith("http://")) {
                Qt.openUrlExternally(u);
                return;
            }
            // A toast as well as the console message, which the user
            // does not see.
            console.warn("AboutPage.LinkButton: refusing to open non-http(s) URL:", u);
            if (root.hostWindow !== null && typeof root.hostWindow.showToast === "function")
                root.hostWindow.showToast(PlasmaZonesI18n.i18n("Cannot open this link"));
        }

        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Icon {
                source: linkButton.linkIcon
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
            }

            Label {
                text: linkButton.linkText
                Layout.fillWidth: true
                // Elide, do not wrap. The What is new label above says why.
                elide: Text.ElideRight
                color: Kirigami.Theme.linkColor
            }

            Kirigami.Icon {
                source: "arrow-right"
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                opacity: 0.5
            }
        }
    }
}
