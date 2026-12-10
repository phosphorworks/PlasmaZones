// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.phosphor.control

// "Appearance → Decorations → General" page. The window border, title-bar, and
// gap values are plain config settings (Windows.* and Gaps.*), bound by the
// anchors of the page data; per-window overrides remain ordinary
// higher-priority rules edited on the Rules page.
SettingsFlickable {
    id: root

    // PageHost sets both before the page's bindings run, because this page's
    // registry entry passes context (PageRegistry::Entry::passesContext).
    // `controller` is this page's ConfigPage, with the data
    // windowAppearancePageEntries() in pagedata.cpp, and the parts `scope` and
    // `overrides` (the autotile overrides) of the per-monitor Gaps card.
    // settingsApp is declared even though this page does not read it:
    // PageHost passes it to every such page, and assigning it to a page that
    // lacks the property logs an error on every build.
    required property QtObject controller
    required property ApplicationController settingsApp
    // The `view` slice: advanced mode, for the advancedOnly cards and rows.
    readonly property QtObject view: root.controller.parts.view

    // The Borders and Opacity cards hide their detail rows while their master
    // toggle is off through the card's own body gate: the toggle disables the
    // body, and a disabled SettingsRow or SettingsSeparator hides itself.
    // The title-bar scope row is only meaningful while title bars are hidden.
    readonly property bool hideTitleBarsOn: root.controller.values.hideTitleBars

    // Simple/advanced split on this page: simple mode keeps the everyday
    // decoration controls (border on/off + width/radius/colour, hide title
    // bars, gaps); the power surfaces (the per-window "Apply to" scope pickers
    // for border, title bar and opacity+tint, focus-fade timing, window
    // filtering, the performance card) declare `advancedOnly: true` on their
    // card or row. Note the opacity+tint card itself stays in simple mode; only
    // its scope picker and the separator beside it are advanced.

    // Blur-quality tiers for the Blur card: a multiplier on the buffer-pass
    // resolution each decoration pack declares. Fixed tiers rather than a free
    // slider, because the useful values cluster at halve / keep / double and
    // the effect clamps the product into its allocator band anyway. The
    // schema's legal band is deliberately wider than these tiers (down to
    // 0.25, hand-edit headroom); blurQualityIndex() highlights the nearest
    // tier for an off-tier stored value. i18nc contexts because the single
    // app-wide translation catalogue would otherwise share these bare
    // adjectives with any future "Low"/"High" elsewhere.
    readonly property var blurQualityOptions: [
        {
            text: i18nc("@item:inlistbox decoration blur quality", "Low"),
            value: 0.5
        },
        {
            text: i18nc("@item:inlistbox decoration blur quality", "Balanced"),
            value: 1.0
        },
        {
            text: i18nc("@item:inlistbox decoration blur quality", "High"),
            value: 2.0
        }
    ]

    // Nearest tier for the stored multiplier, so a hand-edited config value
    // still highlights the closest option instead of a blank combo. A
    // non-finite value (nothing produces one today) falls back to the
    // Balanced tier, the shipped default, rather than accidentally reading
    // as "Low" out of the comparison seeding.
    function blurQualityIndex(value) {
        if (!isFinite(value))
            return 1;
        var best = 0;
        for (var i = 1; i < root.blurQualityOptions.length; ++i) {
            if (Math.abs(root.blurQualityOptions[i].value - value) < Math.abs(root.blurQualityOptions[best].value - value)) {
                best = i;
            }
        }
        return best;
    }

    // The tint colour is always stored opaque. The opacity-tint shader ignores
    // the colour's own alpha and uses the tint strength slider as the sole
    // control, so storing a translucent colour would silently discard
    // information the user thought they set. Scaling the wash by both was the
    // double-apply the shader was changed to avoid, so do not reintroduce it
    // here by storing alpha. Takes the row's 8-digit #AARRGGBB string.
    function hexToOpaqueHex(hex) {
        return "#FF" + hex.slice(3);
    }

    // Reads and writes the gaps of the screen in scope, for the Gaps card.
    PerScreenOverrideHelper {
        id: psHelper

        controller: root.controller
        // Shared app-wide scope — a monitor picked on any per-monitor page
        // stays picked here.
        scope: root.controller.parts.scope
        overrides: root.controller.parts.overrides
    }

    contentHeight: content.implicitHeight
    clip: true

    ColumnLayout {
        id: content

        width: parent.width
        spacing: Kirigami.Units.largeSpacing

        // =================================================================
        // Borders Card — the master "show border" toggle plus width/radius.
        // =================================================================
        SettingsCard {
            Layout.fillWidth: true
            headerText: i18n("Borders")
            searchAnchor: "borders"
            showToggle: true
            toggleChecked: root.controller.values.borders
            onToggleClicked: checked => root.controller.values.borders = checked
            collapsible: true

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                // Easy/custom mode split: any decoration shader pack on a
                // window replaces this plain border outright (see the effect's
                // updateWindowDecoration), so say so where the border is edited.
                // Follows the body gate like the rows below.
                Label {
                    Layout.fillWidth: true
                    // The inset of the rows below, so the note starts where their titles do.
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    visible: enabled
                    text: i18n("Windows that use custom decoration shaders show those instead of this border.")
                    font.italic: true
                    color: Kirigami.Theme.disabledTextColor
                    wrapMode: Text.WordWrap
                }

                SettingsRow {
                    advancedOnly: true
                    advancedMode: root.view.advancedMode
                    title: i18n("Apply to")
                    searchAnchor: "borderScope"
                    description: i18n("Which windows get a border")

                    ConfigComboBox {
                        Accessible.name: i18n("Apply borders to")
                        controller: root.controller
                        anchor: "borderScope"
                    }
                }

                SettingsSeparator {
                    advancedOnly: true
                    advancedMode: root.view.advancedMode
                }

                SettingsRow {
                    title: i18n("Border width")
                    searchAnchor: "borderWidth"
                    description: i18n("Thickness of the colored border around windows")

                    ConfigSpinBox {
                        accessibleName: i18n("Border width")
                        controller: root.controller
                        anchor: "borderWidth"
                    }
                }

                SettingsSeparator {}

                SettingsRow {
                    title: i18n("Corner radius")
                    searchAnchor: "cornerRadius"
                    description: i18n("Roundness of the border corners (0 for square)")

                    ConfigSpinBox {
                        accessibleName: i18n("Corner radius")
                        controller: root.controller
                        anchor: "cornerRadius"
                    }
                }

                SettingsSeparator {}

                // ── Border colours — a border concern, so they live in this
                // card. Theme-fallback keys with the standard EMPTY sentinel;
                // the DAEMON resolves the sentinel before the value crosses
                // D-Bus, so the effect only ever sees concrete colours. (The
                // rules vocabulary still spells its sentinel "accent", because
                // a rule param's empty slot already means "unset".)
                ThemeFallbackColorRow {
                    title: i18n("Active border color")
                    // Overridden because the title already says "color".
                    swatchAccessibleName: i18nc("@action:button", "Active border color")
                    searchAnchor: "activeBorderColor"
                    description: i18n("Border color for the focused window. Follows the color scheme unless you pick one.")

                    storedColor: root.controller.values.activeBorderColor
                    // The colour the focused border actually draws while it
                    // follows the scheme: the live zone highlight, alpha
                    // included — which is the scheme accent unless the user
                    // pinned the zone colour. The "Color scheme" fallback
                    // label stays deliberately loose; the swatch preview is
                    // the truthful part.
                    themeColor: appSettings.highlightColor
                    picker: borderColorDialog
                    onColorChosen: function (hex) {
                        root.controller.values.activeBorderColor = hex;
                    }
                }

                SettingsSeparator {}

                ThemeFallbackColorRow {
                    title: i18n("Inactive border color")
                    // See the active row above.
                    swatchAccessibleName: i18nc("@action:button", "Inactive border color")
                    searchAnchor: "inactiveBorderColor"
                    description: i18n("Border color for unfocused windows. Follows the color scheme unless you pick one.")

                    storedColor: root.controller.values.inactiveBorderColor
                    // The unfocused border follows the system INACTIVE colour
                    // (alpha included), not the accent, matching what the
                    // border actually draws.
                    themeColor: appSettings.inactiveColor
                    picker: borderColorDialog
                    onColorChosen: function (hex) {
                        root.controller.values.inactiveBorderColor = hex;
                    }
                }
            }
        }

        // =================================================================
        // Opacity Card — the plain opacity+tint layer: fades matched windows
        // and can wash them with a colour, rendered by the reserved
        // opacity-tint decoration shader. Custom decoration shaders replace
        // it wholesale, mirroring the Borders card above.
        // =================================================================
        SettingsCard {
            Layout.fillWidth: true
            headerText: i18n("Opacity and tint")
            searchAnchor: "opacityTint"
            showToggle: true
            toggleChecked: root.controller.values.opacityTint
            onToggleClicked: checked => root.controller.values.opacityTint = checked
            collapsible: true

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                // Follows the body gate like the rows below.
                Label {
                    Layout.fillWidth: true
                    // The inset of the rows below, so the note starts where their titles do.
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    visible: enabled
                    text: i18n("Windows that use custom decoration shaders show those instead of this opacity and tint.")
                    font.italic: true
                    color: Kirigami.Theme.disabledTextColor
                    wrapMode: Text.WordWrap
                }

                SettingsRow {
                    // Same treatment as the border / title-bar scope rows:
                    // the per-window "Apply to" picker is advanced depth.
                    advancedOnly: true
                    advancedMode: root.view.advancedMode
                    title: i18n("Apply to")
                    searchAnchor: "opacityTintScope"
                    description: i18n("Which windows are faded and tinted")

                    ConfigComboBox {
                        Accessible.name: i18n("Apply opacity and tint to")
                        controller: root.controller
                        anchor: "opacityTintScope"
                    }
                }

                SettingsSeparator {
                    // Pairs with the advanced "Apply to" row above: in simple
                    // mode the card leads straight with the Opacity slider.
                    advancedOnly: true
                    advancedMode: root.view.advancedMode
                }

                SettingsRow {
                    title: i18n("Opacity")
                    searchAnchor: "windowOpacity"
                    description: i18n("How visible matched windows stay, where 100% is fully opaque")

                    ConfigPercentSlider {
                        accessibleName: i18n("Opacity")
                        controller: root.controller
                        anchor: "windowOpacity"
                    }
                }

                SettingsSeparator {}

                SettingsRow {
                    title: i18n("Tint strength")
                    searchAnchor: "tintStrength"
                    description: i18n("How strongly the tint color blends over the window, where 0% keeps it untinted")

                    ConfigPercentSlider {
                        accessibleName: i18n("Tint strength")
                        controller: root.controller
                        anchor: "tintStrength"
                    }
                }

                SettingsSeparator {}

                ThemeFallbackColorRow {
                    id: tintColorRow

                    title: i18n("Tint color")
                    // Overridden because the title already says "color".
                    swatchAccessibleName: i18nc("@action:button", "Tint color")
                    searchAnchor: "tintColor"
                    description: i18n("Color the window is washed with when the tint strength is above zero. Follows the color scheme unless you pick one.")

                    storedColor: root.controller.values.tintColor
                    // Preview the live highlight the tint follows — with its
                    // alpha stripped, because the tint contract on this page
                    // is "stored opaque, strength is the sole alpha" and the
                    // shader ignores the colour's own alpha. Showing the
                    // highlight's zone alpha would make the swatch jump from
                    // half-transparent to solid the moment a colour is picked.
                    themeColor: Qt.rgba(appSettings.highlightColor.r, appSettings.highlightColor.g, appSettings.highlightColor.b, 1)
                    picker: tintColorDialog
                    onColorChosen: function (hex) {
                        // Stored opaque unless it is the row's own sentinel;
                        // the tint strength slider is the sole alpha (see
                        // hexToOpaqueHex).
                        root.controller.values.tintColor = hex === tintColorRow.sentinel ? hex : root.hexToOpaqueHex(hex);
                    }
                }
            }
        }

        // =================================================================
        // Decorations Card — hide title bars.
        // =================================================================
        SettingsCard {
            Layout.fillWidth: true
            headerText: i18n("Decorations")
            searchAnchor: "decorations"
            collapsible: true

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                SettingsRow {
                    title: i18n("Hide title bars")
                    searchAnchor: "hideTitleBars"
                    description: i18n("Remove window title bars, restored when a window floats")

                    ConfigSwitch {
                        accessibleName: i18n("Hide title bars")
                        controller: root.controller
                        anchor: "hideTitleBars"
                    }
                }

                SettingsSeparator {
                    advancedOnly: true
                    advancedMode: root.view.advancedMode
                    enabled: root.hideTitleBarsOn
                }

                SettingsRow {
                    advancedOnly: true
                    advancedMode: root.view.advancedMode
                    enabled: root.hideTitleBarsOn
                    title: i18n("Apply to")
                    searchAnchor: "hideTitleBarsScope"
                    description: i18n("Which windows lose their title bar")

                    ConfigComboBox {
                        Accessible.name: i18n("Hide title bars on")
                        controller: root.controller
                        anchor: "hideTitleBarsScope"
                    }
                }

                SettingsSeparator {
                    advancedOnly: true
                    advancedMode: root.view.advancedMode
                }

                SettingsRow {
                    advancedOnly: true
                    advancedMode: root.view.advancedMode
                    title: i18n("Focus fade duration")
                    searchAnchor: "focusFadeDuration"
                    description: i18n("How long decorations take to fade between focused and unfocused. Zero switches instantly.")

                    SettingsSlider {
                        accessibleName: i18n("Focus fade duration")
                        from: root.controller.meta("focusFadeDuration").minimum
                        to: root.controller.meta("focusFadeDuration").maximum
                        stepSize: 10
                        tickMarkStepSize: 100
                        value: root.controller.values.focusFadeDuration
                        valueSuffix: " " + i18nc("milliseconds, unit appended to a slider value", "ms")
                        // The width of the value of "Idle after" below, so the two sliders end in one column.
                        labelWidth: Kirigami.Units.gridUnit * 5
                        onMoved: value => {
                            root.controller.values.focusFadeDuration = Math.round(value);
                        }
                    }
                }
            }
        }

        // =================================================================
        // Window Filtering Card — which windows get a border at all. Shared
        // component (also on the General page and, through
        // AnimationWindowFilterCard, the Animations pages), bound here to the
        // independent Decorations.WindowFiltering group. The transient toggle
        // is real here: turning it off draws borders onto dialogs / popups.
        // Defaults preserve prior behavior (transients skipped, no size
        // threshold).
        // =================================================================
        WindowFilterCard {
            Layout.fillWidth: true
            // Advanced-only: which windows get decorated is a power filter.
            advancedOnly: true
            advancedMode: root.view.advancedMode

            excludeTransient: root.controller.values.excludeTransient
            transientDescription: i18n("Skip borders for dialogs, popups, and menus")
            transientAccessibleName: i18n("Exclude transient windows from decorations")
            onExcludeTransientToggled: value => {
                root.controller.values.excludeTransient = value;
            }

            minWidth: root.controller.values.minimumWindowWidth
            minWidthFrom: root.controller.meta("minimumWindowWidth").minimum
            minWidthTo: root.controller.meta("minimumWindowWidth").maximum
            minWidthDescription: i18n("Windows narrower than this get no border")
            minWidthDisabledDescription: i18n("Disabled (no width threshold)")
            minWidthAccessibleName: i18n("Minimum window width for decorations")
            onMinWidthModified: value => {
                root.controller.values.minimumWindowWidth = value;
            }

            minHeight: root.controller.values.minimumWindowHeight
            minHeightFrom: root.controller.meta("minimumWindowHeight").minimum
            minHeightTo: root.controller.meta("minimumWindowHeight").maximum
            minHeightDescription: i18n("Windows shorter than this get no border")
            minHeightDisabledDescription: i18n("Disabled (no height threshold)")
            minHeightAccessibleName: i18n("Minimum window height for decorations")
            onMinHeightModified: value => {
                root.controller.values.minimumWindowHeight = value;
            }
        }

        // =====================================================================
        // BLUR CARD
        // =====================================================================
        // The base blur every glass-family decoration pack builds on renders at
        // the pack's declared buffer resolution. This card scales that
        // resolution globally, which is the per-frame cost lever (the
        // Performance card below gates WHEN the chain animates instead). Stays
        // in simple mode: on an integrated GPU this single knob is the
        // difference between affordable and expensive blur, and it changes
        // what the user sees. Placed with the decoration cards rather than
        // after Gaps, since it only affects decoration shader packs.
        SettingsCard {
            Layout.fillWidth: true
            headerText: i18n("Blur")
            searchAnchor: "decorationBlur"
            collapsible: true

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                // Same caveat pattern as the border card's shader note above:
                // this knob only does anything for windows wearing a
                // decoration shader pack.
                Label {
                    Layout.fillWidth: true
                    // The inset of the rows below, so the note starts where their titles do.
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    text: i18n("This applies to windows that use decoration shader packs with blur.")
                    font.italic: true
                    color: Kirigami.Theme.disabledTextColor
                    wrapMode: Text.WordWrap
                }

                SettingsRow {
                    title: i18n("Blur quality")
                    searchAnchor: "decorationBlurQuality"
                    description: i18n("How sharply decoration shaders compute their blur, relative to what each shader pack chooses for itself. Lower is cheaper on the graphics card and looks a little softer in motion. Higher is sharper and costs more.")

                    WideComboBox {
                        Accessible.name: i18n("Blur quality")
                        textRole: "text"
                        model: root.blurQualityOptions
                        currentIndex: root.blurQualityIndex(root.controller.values.decorationBlurQuality)
                        onActivated: index => root.controller.values.decorationBlurQuality = root.blurQualityOptions[index].value
                    }
                }
            }
        }

        // =================================================================
        // Gaps Card — the unified inner/outer gap model, config-backed. Smart
        // gaps is tiling-only and lives on the Tiling → Window page, so it is
        // hidden here.
        // =================================================================
        GapsSettingsCard {
            Layout.fillWidth: true
            searchAnchor: "gaps"
            controller: root.controller
            scopeHelper: psHelper
            primaryGapLabel: i18n("Inner gap")
            primaryGapDescription: i18n("Space between windows")
            outerGapLabel: i18n("Outer gap")
            outerGapDescription: i18n("Space from the screen edges to windows")
            // Per-monitor scope chip. "All Monitors" edits the global gap
            // config; a specific monitor edits its per-screen override. The
            // chip reports and clears the "gap" section of the autotile
            // overrides.
            scopeEnabled: true
            scope: root.controller.parts.scope
            scopeOverrides: root.controller.parts.overrides
            scopeSection: "gap"
        }

        // =====================================================================
        // PERFORMANCE CARD
        // =====================================================================
        // An animated decoration pack redraws every window wearing it on every
        // frame, and that alone keeps the graphics card in its highest power
        // state for as long as the packs are on screen. What costs is not how
        // much each frame draws, it is that there is a frame to draw at all —
        // so these bound WHEN decorations animate rather than how much they do.
        // Lives here, next to the decoration settings themselves, because this is
        // where someone looks when their fans spin up after engaging a pack.
        SettingsCard {
            Layout.fillWidth: true
            headerText: i18n("Performance")
            searchAnchor: "decorationPerformance"
            // Advanced-only: decoration animation power tuning.
            advancedOnly: true
            advancedMode: root.view.advancedMode
            collapsible: true

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                SettingsRow {
                    title: i18n("Animate only the active window")
                    searchAnchor: "decorationAnimateFocusedOnly"
                    description: i18n("Other windows keep their decoration but stop moving. Saves graphics card use roughly in proportion to how many windows you have open. Panels and applet popups keep animating, because a panel is never the active window.")

                    ConfigSwitch {
                        accessibleName: i18n("Animate only the active window")
                        controller: root.controller
                        anchor: "decorationAnimateFocusedOnly"
                    }
                }

                SettingsRow {
                    title: i18n("Stop while a window is fullscreen")
                    searchAnchor: "decorationSuppressWhileFullscreen"
                    description: i18n("Drop every decoration on a monitor while a window on it is fullscreen, the mouse pointer included. Other monitors keep theirs. A fullscreen game or video has no frame to decorate, and it is the last place you want to spend graphics work.")

                    ConfigSwitch {
                        accessibleName: i18n("Stop while a window is fullscreen")
                        controller: root.controller
                        anchor: "decorationSuppressWhileFullscreen"
                    }
                }

                SettingsRow {
                    title: i18n("Pause while you are away")
                    searchAnchor: "decorationPauseWhenIdle"
                    description: i18n("Stop animating decorations once you have been idle, and start again on the first key press or mouse movement.")

                    ConfigSwitch {
                        accessibleName: i18n("Pause while you are away")
                        controller: root.controller
                        anchor: "decorationPauseWhenIdle"
                    }
                }

                SettingsRow {
                    title: i18n("Idle after")
                    searchAnchor: "decorationIdleTimeout"
                    description: i18n("How long to wait with no input before decorations stop animating.")
                    enabled: root.controller.values.decorationPauseWhenIdle

                    SettingsSlider {
                        accessibleName: i18n("Idle after")
                        from: root.controller.meta("decorationIdleTimeout").minimum
                        to: root.controller.meta("decorationIdleTimeout").maximum
                        // The range runs to an hour, so a 1s step would put the
                        // useful half-minute band inside a few pixels of track.
                        stepSize: 5
                        tickMarkStepSize: 300
                        value: root.controller.values.decorationIdleTimeout
                        valueSuffix: " " + i18nc("seconds, unit appended to a slider value", "s")
                        labelWidth: Kirigami.Units.gridUnit * 5
                        onMoved: value => {
                            root.controller.values.decorationIdleTimeout = Math.round(value);
                        }
                    }
                }
            }
        }
    }

    // =====================================================================
    // Color Dialogs — page-level and shared, like the scrolling pages: a page
    // rebuild while a row-scoped dialog is open would tear the popup down
    // under the user. The rows connect transiently and write on accept, so no
    // onAccepted lives here.
    // =====================================================================
    ColorDialog {
        id: borderColorDialog

        options: ColorDialog.ShowAlphaChannel
        title: i18n("Choose Border Color")
    }

    ColorDialog {
        id: tintColorDialog

        // No alpha channel here. Tint strength already controls how strongly
        // the wash lands, and the shader ignores the colour's own alpha.
        title: i18n("Choose Tint Color")
    }

    // Publish the open state so Ctrl+PgUp/PgDown page-stepping cannot swap
    // the page out from under an open page-level dialog — the exact teardown
    // hosting the dialogs at page level exists to prevent. Same pattern
    // (including the standalone-host guard) as RulesPage.
    readonly property bool anyModalOpen: borderColorDialog.visible || tintColorDialog.visible
    onAnyModalOpenChanged: {
        if (typeof window !== "undefined" && window && window._pageOwnedModalOpen !== undefined)
            window._pageOwnedModalOpen = anyModalOpen;
    }
    // Clear a latched true on page swap (RulesPage's own teardown pattern):
    // _pageOwnedModalOpen is a single global flag, and a page destroyed with
    // its dialog up would otherwise leave nav shortcuts dead for the session.
    Component.onDestruction: {
        if (typeof window !== "undefined" && window && window._pageOwnedModalOpen !== undefined)
            window._pageOwnedModalOpen = false;
    }
}
