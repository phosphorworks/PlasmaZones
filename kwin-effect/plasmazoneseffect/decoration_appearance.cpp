// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// Plain window-appearance resolution for the decoration layers: the
// per-window merge of the config-backed appearance defaults (border,
// opacity+tint, title bar — each gated by its own scope token) with the
// per-slot rule overrides resolveWindowAppearance produced. Split out of
// decorations.cpp, which owns the decoration chain. updateWindowDecoration
// remains the sole consumer path.

#include "plasmazoneseffect.h"

#include "shader_resolve.h"
#include "window_query.h"
#include "compositor/effectlogging.h"

#include <effect/effectwindow.h>

#include <PhosphorCompositor/DecorationDefaults.h>
#include <PhosphorProtocol/WindowTypeEnum.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorEngineRules/ActionParams.h>

#include <QColor>
#include <QLoggingCategory>
#include <QString>

#include <optional>

namespace PlasmaZones {

namespace {

// Resolve a config-default appearance-color string (border slots AND the
// tint slot) against the live system color its `accent` sentinel maps to.
// Mirrors resolveWindowAppearance's rule color path: the sentinel yields
// @p systemColor (nullopt when that color is not yet known), an empty string
// contributes nothing, anything else parses as hex. A CURRENT daemon resolves
// its empty follow-the-theme sentinel before the value crosses D-Bus, so this
// normally sees only concrete hex; the accent branch stays for an older
// daemon that still marshals the token (the rule path has its own, separate
// accent resolution in shader_resolve.cpp).
std::optional<QColor> resolveDefaultBorderColor(const QString& value, const QColor& systemColor)
{
    if (value.isEmpty()) {
        return std::nullopt;
    }
    if (value == PhosphorEngineRules::BorderColorToken::Accent) {
        return systemColor.isValid() ? std::optional<QColor>(systemColor) : std::nullopt;
    }
    const QColor color(value);
    if (!color.isValid()) {
        // Unreachable from a current daemon (the store validator snaps any
        // garbage to the sentinel before it can be marshalled), so a hit
        // here means an out-of-spec peer — say so instead of rendering the
        // outcome indistinguishable from a deliberate theme-follow.
        qCWarning(lcEffect) << "Discarding unparseable appearance color" << value;
        return std::nullopt;
    }
    return color;
}

} // namespace

bool PlasmaZonesEffect::windowMatchesAppearanceScope(const QString& scope, KWin::EffectWindow* w,
                                                     const QString& windowId) const
{
    if (!w) {
        return false;
    }
    namespace WAS = PhosphorCompositor::WindowAppearanceScope;
    if (scope == WAS::All) {
        return true;
    }
    if (scope == WAS::Tiled) {
        // A window that any placement mode holds: a snap zone, the autotile
        // stack or the scroll strip. Read the placement record (written
        // synchronously on commit), NOT the NavigationHandler zone cache:
        // markWindowSnapped builds the border synchronously before the async
        // windowStateChanged that fills that cache lands, so reading it here
        // would miss a just-snapped window's default border until the next
        // full sweep.
        return m_placement.isPlaced(windowId);
    }
    if (scope == WAS::Normal) {
        return windowTypeFor(w) == PhosphorProtocol::WindowType::Normal && !windowIsTransient(w);
    }
    // Unknown / empty token: contribute no default (the settings side validates
    // the token to one of the three above).
    return false;
}

ResolvedWindowAppearance PlasmaZonesEffect::resolveEffectiveWindowAppearance(KWin::EffectWindow* w,
                                                                             const QString& windowId) const
{
    // Start from the user rule appearance (per-slot optionals). resolveWindowAppearance
    // returns nullopt when no rule fills any slot, including the empty-rule-set case;
    // an empty struct then carries only the config-default fills below.
    std::optional<ResolvedWindowAppearance> ruleOvr;
    if (w && !m_shaderManager.animationRuleSet().isEmpty()) {
        ruleOvr = resolveWindowAppearance(resolveRuleActions(w, windowId), m_borderAccentColor, m_borderInactiveColor);
    }
    ResolvedWindowAppearance out = ruleOvr.value_or(ResolvedWindowAppearance{});

    const WindowAppearanceDefault& def = m_windowAppearanceDefault;

    // Border slots: fill each slot the rules left unset from the config default,
    // but only when the window matches the border scope. An engaged rule slot
    // (even a rule value of false / 0) is left untouched — rules win per slot.
    if (windowMatchesAppearanceScope(def.borderScope, w, windowId)) {
        if (!out.showBorder) {
            out.showBorder = def.showBorder;
        }
        if (!out.borderWidth) {
            out.borderWidth = def.borderWidth;
        }
        if (!out.borderRadius) {
            out.borderRadius = def.borderRadius;
        }
        if (!out.activeColor) {
            out.activeColor = resolveDefaultBorderColor(def.activeColor, m_borderAccentColor);
        }
        if (!out.inactiveColor) {
            out.inactiveColor = resolveDefaultBorderColor(def.inactiveColor, m_borderInactiveColor);
        }
    }
    // Mirror the rule path: an unset inactive color falls back to the active one
    // so an active-only default keeps its border color when the window unfocuses.
    if (!out.inactiveColor) {
        out.inactiveColor = out.activeColor;
    }

    // Plain opacity+tint layer slots: same per-slot fill as the border above,
    // gated by the layer's own scope. An engaged rule slot (including a
    // SetOpacityTintVisible=false veto) is left untouched. `opacity` has no
    // rule slot, so the config value always fills it here when in scope.
    if (windowMatchesAppearanceScope(def.opacityTintScope, w, windowId)) {
        if (!out.showOpacityTint) {
            out.showOpacityTint = def.showOpacityTint;
        }
        if (!out.opacity) {
            out.opacity = def.opacity;
        }
        if (!out.tintStrength) {
            out.tintStrength = def.tintStrength;
        }
        if (!out.tintColor) {
            out.tintColor = resolveDefaultBorderColor(def.tintColor, m_borderAccentColor);
        }
    }

    // Title-bar slot: the config default only ever contributes a HIDE (true).
    // A config value of false means "no opinion" (show the native title bar),
    // NOT a force-show veto — that veto semantic (engaged false) is reserved for
    // an explicit SetHideTitleBar=false rule, so leave the slot unset when the
    // default is off. Fill only when the default hides AND the window is in scope.
    if (!out.hideTitleBar && def.hideTitleBar && windowMatchesAppearanceScope(def.titleBarScope, w, windowId)) {
        out.hideTitleBar = true;
    }
    return out;
}

bool PlasmaZonesEffect::titleBarHiddenWhenFree(KWin::EffectWindow* w, const QString& windowId) const
{
    if (!w || isRuleShieldedSurface(w)) {
        return false;
    }
    // The rule slot first, as resolveEffectiveWindowAppearance does, for the
    // window as a floating one. The rule cache holds the verdict of the
    // window in its zone, so the free query resolves without it.
    if (!m_shaderManager.animationRuleSet().isEmpty()) {
        const PhosphorRules::WindowQuery query = ruleQuery(w, QString(), true);
        if (query.hasWindow()) {
            const std::optional<ResolvedWindowAppearance> rules = resolveWindowAppearance(
                m_shaderManager.animationRuleEvaluator().resolve(query), m_borderAccentColor, m_borderInactiveColor);
            if (rules && rules->hideTitleBar) {
                return *rules->hideTitleBar;
            }
        }
    }
    // The config default. A free window is in no placement, so the tiled
    // scope does not match it.
    namespace WAS = PhosphorCompositor::WindowAppearanceScope;
    const WindowAppearanceDefault& def = m_windowAppearanceDefault;
    return def.hideTitleBar && def.titleBarScope != WAS::Tiled
        && windowMatchesAppearanceScope(def.titleBarScope, w, windowId);
}

} // namespace PlasmaZones
