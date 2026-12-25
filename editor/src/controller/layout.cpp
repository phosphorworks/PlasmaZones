// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../EditorController.h"
#include "common/plasmazoneslogging.h"
#include "common/engineruntimenamespace.h"
#include "../EditorGapsModel.h"
#include "../services/EditorIpcClient.h"
#include "../services/ILayoutService.h"
#include "../services/ZoneManager.h"
#include "../undo/UndoController.h"
#include <PhosphorEngineRuntime/Constants.h>
#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorEngineRuntime/ScreenScale.h>
#include <PhosphorEngineRuntime/Utils.h>
#include <PhosphorIdentity/VirtualScreenId.h>
#include <PhosphorIpc/IpcProtocol.h>
#include <PhosphorLayoutApi/LayoutId.h>
#include <PhosphorPlacementIpc/Names.h>
#include <PhosphorPlacementIpc/PlacementTypes.h>
#include <PhosphorZones/Layout.h>
#include <PhosphorZones/LayoutUtils.h>

#include "phosphor_i18n.h"
#include <utility>
#include <QByteArray>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QUuid>
#include <PhosphorScreens/ScreenIdentity.h>

namespace PlasmaZones {

namespace {

qreal scaleFromScreenGeometry(const QRect& geometry, const QSize& pixelSize)
{
    if (!pixelSize.isValid() || pixelSize.width() <= 0 || pixelSize.height() <= 0 || geometry.width() <= 0) {
        return 0.0;
    }
    const qreal scale = static_cast<qreal>(pixelSize.width()) / static_cast<qreal>(geometry.width());
    if (!qIsFinite(scale) || scale < MinPlausibleScreenScale || scale > MaxPlausibleScreenScale) {
        return 0.0;
    }
    return scale;
}

} // namespace

// ---------------------------------------------------------------------------
// Group 1 - Screen targeting
// ---------------------------------------------------------------------------

void EditorController::cacheVirtualScreenGeometry(const QString& screenName)
{
    m_virtualScreenSize = QSize();
    m_virtualScreenRect = QRect();
    if (!PhosphorIdentity::VirtualScreenId::isVirtual(screenName)) {
        return;
    }
    for (const CachedScreen& info : std::as_const(m_cachedScreens)) {
        for (const CachedScreenPart& part : info.parts) {
            if (part.screen == screenName && part.geometry.isValid()) {
                m_virtualScreenSize = part.geometry.size();
                const QString physId = PhosphorIdentity::VirtualScreenId::extractPhysicalId(screenName);
                QScreen* physScreen = PhosphorScreens::ScreenIdentity::findByIdOrName(physId);
                const QPoint physOrigin = physScreen ? physScreen->geometry().topLeft() : info.geometry.topLeft();
                m_virtualScreenRect = QRect(part.geometry.topLeft() - physOrigin, part.geometry.size());
                return;
            }
        }
    }
}

void EditorController::ensureTargetScreenScale()
{
    if (m_targetScreenScale > 0.0) {
        return;
    }
    QString screenId = m_targetScreen;
    if (screenId.isEmpty()) {
        if (QScreen* primary = QGuiApplication::primaryScreen()) {
            screenId = PhosphorScreens::ScreenIdentity::identifierFor(primary);
        }
    }
    if (screenId.isEmpty()) {
        return;
    }
    const bool isVirtual = PhosphorIdentity::VirtualScreenId::isVirtual(screenId);
    const QStringList variants =
        isVirtual ? QStringList{screenId} : PhosphorScreens::ScreenIdentity::variantsFor(screenId);
    for (const CachedScreen& info : std::as_const(m_cachedScreens)) {
        if (!isVirtual
            && (variants.contains(info.screen) || (!info.output.isEmpty() && variants.contains(info.output)))) {
            const qreal scale = scaleFromScreenGeometry(info.geometry, info.pixelSize);
            if (scale > 0.0) {
                m_targetScreenScale = scale;
                m_targetScreenPixelSize = info.pixelSize;
            }
            return;
        }
        for (const CachedScreenPart& part : info.parts) {
            if (part.screen == screenId) {
                const qreal scale = scaleFromScreenGeometry(part.geometry, part.pixelSize);
                if (scale > 0.0) {
                    m_targetScreenScale = scale;
                    m_targetScreenPixelSize = part.pixelSize;
                }
                return;
            }
        }
    }
}

void EditorController::applyCachedScreenGeometryForTarget()
{
    const QSize previous = targetScreenSize();
    const QRect previousVirtualRect = m_virtualScreenRect;
    cacheVirtualScreenGeometry(m_targetScreen);
    m_targetScreenScale = 0.0;
    m_targetScreenPixelSize = QSize();
    if (m_fixedGeometryInDevicePixels) {
        ensureTargetScreenScale();
    }

    QString screenId = m_targetScreen;
    const bool isVirtual = PhosphorIdentity::VirtualScreenId::isVirtual(screenId);
    if (!isVirtual) {
        QScreen* screen = PhosphorScreens::ScreenIdentity::findByIdOrName(m_targetScreen);
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        if (screen) {
            screenId = PhosphorScreens::ScreenIdentity::identifierFor(screen);
        }
    }
    const QStringList variants =
        isVirtual ? QStringList{screenId} : PhosphorScreens::ScreenIdentity::variantsFor(screenId);
    for (const CachedScreen& info : std::as_const(m_cachedScreens)) {
        if (!isVirtual && (variants.contains(info.screen) || (!info.output.isEmpty() && variants.contains(info.output)))
            && info.geometry.isValid()) {
            const QRect ag = info.availableGeometry.isValid() ? info.availableGeometry : info.geometry;
            applyUsableAreaInsets(info.geometry, ag, m_targetScreen, /*republishSize*/ false);
            break;
        }
        if (isVirtual) {
            for (const CachedScreenPart& part : info.parts) {
                if (part.screen == screenId && part.geometry.isValid()) {
                    const QRect ag = part.availableGeometry.isValid() ? part.availableGeometry : part.geometry;
                    applyUsableAreaInsets(part.geometry, ag, m_targetScreen, /*republishSize*/ false);
                    break;
                }
            }
        }
    }
    republishTargetScreenSize(previous);
    // When virtual-screen coordinates arrive or change asynchronously from
    // screens.list(), notify EditorWindow so showFullScreenOnTargetScreen()
    // remaps the window onto the virtual-screen region.
    if (m_virtualScreenRect != previousVirtualRect) {
        Q_EMIT targetScreenChanged();
    }
}

QVariantList EditorController::screenModel() const
{
    if (!m_availableScreenIds.isEmpty()) {
        return m_screenModel;
    }

    // Fallback: use Qt's physical screens (editor opened before daemon responded)
    QVariantList model;
    for (QScreen* screen : QGuiApplication::screens()) {
        QVariantMap entry;
        entry[QStringLiteral("name")] = PhosphorScreens::ScreenIdentity::identifierFor(screen);
        entry[QStringLiteral("displayName")] = screen->name();
        model.append(entry);
    }
    return model;
}

void EditorController::refreshScreensFromIpc()
{
    if (!m_ipcClient || !m_ipcClient->isConnected()) {
        return;
    }
    const quint64 gen = ++m_screensRequestGen;
    m_ipcClient->call(
        PhosphorPlacementIpc::Target::Screens, QLatin1StringView("list"), QJsonArray{}, this,
        [this, gen](const PhosphorIpc::IpcReply& reply) {
            if (gen != m_screensRequestGen || reply.isError() || !reply.result.isArray()) {
                return;
            }
            const QList<PhosphorPlacementIpc::ScreenInfo> screens =
                PhosphorPlacementIpc::listFromJson<PhosphorPlacementIpc::ScreenInfo>(reply.result.toArray());
            QList<CachedScreen> cached;
            cached.reserve(screens.size());
            for (const PhosphorPlacementIpc::ScreenInfo& info : screens) {
                CachedScreen entry;
                entry.screen = info.screen;
                entry.output = info.output;
                entry.geometry = info.geometry;
                entry.availableGeometry = info.availableGeometry;
                entry.primary = info.primary;
                entry.pixelSize = info.pixelSize;
                entry.parts.reserve(info.parts.size());
                for (const PhosphorPlacementIpc::ScreenPart& part : info.parts) {
                    entry.parts.append(CachedScreenPart{
                        .screen = part.screen,
                        .index = part.index,
                        .name = part.name,
                        .geometry = part.geometry,
                        .availableGeometry = part.availableGeometry,
                        .pixelSize = part.pixelSize,
                    });
                }
                cached.append(std::move(entry));
            }
            m_cachedScreens = std::move(cached);

            QStringList screenIds;
            QVariantList model;
            qreal newPrimaryScale = m_primaryScreenScale;
            for (const PhosphorPlacementIpc::ScreenInfo& info : screens) {
                if (info.primary) {
                    const qreal scale = scaleFromScreenGeometry(info.geometry, info.pixelSize);
                    if (scale > 0.0) {
                        newPrimaryScale = scale;
                    }
                }
                if (!info.parts.isEmpty()) {
                    for (const PhosphorPlacementIpc::ScreenPart& part : info.parts) {
                        screenIds.append(part.screen);
                        QVariantMap entry;
                        entry[QStringLiteral("name")] = part.screen;
                        entry[QStringLiteral("displayName")] = part.name.isEmpty()
                            ? PhosphorI18n::tr("VS%1", "@item fallback name for an unnamed virtual screen")
                                  .arg(part.index + 1)
                            : part.name;
                        model.append(entry);
                    }
                } else {
                    screenIds.append(info.screen);
                    QVariantMap entry;
                    entry[QStringLiteral("name")] = info.screen;
                    QScreen* qscreen = PhosphorScreens::ScreenIdentity::findByIdOrName(info.screen);
                    entry[QStringLiteral("displayName")] = !info.output.isEmpty() ? info.output
                        : qscreen                                                 ? qscreen->name()
                                                                                  : info.screen;
                    model.append(entry);
                }
            }

            if (screenIds != m_availableScreenIds || model != m_screenModel) {
                m_availableScreenIds = screenIds;
                m_screenModel = model;
                Q_EMIT availableScreenIdsChanged();
            }

            if (!qFuzzyCompare(1.0 + m_primaryScreenScale, 1.0 + newPrimaryScale)) {
                m_primaryScreenScale = newPrimaryScale;
                recalcLocalLayouts();
            }

            applyCachedScreenGeometryForTarget();
        });
}

void EditorController::refreshAvailableScreens()
{
    refreshScreensFromIpc();
}

// Carry out a screen switch: swap the target, then load whatever layout that
// screen is assigned. All entry points (setTargetScreen when nothing is
// unsaved, confirmPendingTargetScreen once the user has answered the prompt,
// the forced plain-screen launch shape, and a launch whose named template
// failed to load on a fresh editor) land here so the switch itself is
// written once.
void EditorController::applyTargetScreen(const QString& screenName, bool forceLayoutMode)
{
    if (forceLayoutMode) {
        // The forwarded plain-screen launch edits the screen's assigned
        // LAYOUT: the mode and preview flips happen here, at the moment the
        // switch actually applies, so a parked-and-canceled request leaves
        // a template or preview session untouched.
        setEditorModeInternal(ModeLayout);
        setPreviewMode(false);
    } else if (m_editorMode == ModeScrollingTemplate) {
        // Templates are screen-portable: a screen switch in template mode
        // moves the window without loading that screen's layout over the
        // template. The screen selector is hidden in template mode, so this
        // guards programmatic switches that did not opt into forceLayoutMode.
        setTargetScreenDirect(screenName);
        return;
    }

    const QSize sizeBeforeSwitch = targetScreenSize();
    const QString previousLayout = m_layoutId;
    m_targetScreen = screenName;

    cacheVirtualScreenGeometry(screenName);
    // The scale belongs to the previous output. loadLayout fetches the new
    // one if the incoming layout counts device pixels.
    m_targetScreenScale = 0.0;
    m_targetScreenPixelSize = QSize();

    Q_EMIT targetScreenChanged();
    refreshUsableAreaInsets();

    if (!screenName.isEmpty() && m_layoutService) {
        const quint64 loadGen = ++m_loadGen;
        ++m_launchCheckGen;
        setLoading(true);
        runWhenIpcSettled([this, loadGen, screenName, previousLayout, sizeBeforeSwitch]() {
            if (loadGen != m_loadGen || !m_layoutService) {
                return;
            }
            m_layoutService->getLayoutIdForScreen(
                screenName, this,
                [this, loadGen, screenName, previousLayout, sizeBeforeSwitch](const QString& layoutId) {
                    if (loadGen != m_loadGen) {
                        return;
                    }
                    qCDebug(lcEditor) << "applyTargetScreen:" << screenName << "daemon returned layoutId:" << layoutId
                                      << "current layoutId:" << previousLayout;
                    if (!layoutId.isEmpty()) {
                        // loadLayoutInternal() owns its own m_loadGen stamp and
                        // drops this callback if a later load supersedes it.
                        loadLayoutInternal(layoutId, [this, layoutId, sizeBeforeSwitch](bool ok) {
                            if (!ok) {
                                qCWarning(lcEditor) << "applyTargetScreen: assigned layout" << layoutId
                                                    << "failed to load - creating new layout";
                                createNewLayout();
                            }
                            if (targetScreenSize() != sizeBeforeSwitch) {
                                Q_EMIT targetScreenSizeChanged();
                            }
                        });
                    } else {
                        qCInfo(lcEditor) << "No layout assigned to screen" << screenName << "- creating new layout";
                        createNewLayout();
                        if (targetScreenSize() != sizeBeforeSwitch) {
                            Q_EMIT targetScreenSizeChanged();
                        }
                    }
                });
        });
        return;
    }

    // No layout will be loaded, so the loaded one stays: fetch its scale
    // for the new output if it needs one, then publish the new size.
    if (m_fixedGeometryInDevicePixels) {
        ensureTargetScreenScale();
    }
    republishTargetScreenSize(sizeBeforeSwitch);
}

void EditorController::setTargetScreen(const QString& screenName)
{
    if (m_targetScreen == screenName) {
        return;
    }

    // The switch loads the new screen's layout over the current one, so any
    // unsaved edits go with it. Park the request and let the UI ask the user
    // rather than deciding for them. targetScreen() keeps reporting the old
    // screen until the answer arrives, which is what holds the screen-selector
    // binding on the current screen while the prompt is up.
    if (m_hasUnsavedChanges) {
        // A fresh ordinary park deliberately supersedes any earlier parked
        // launch, intent included: the user's newest request wins, and the
        // prompt describes the newest screen.
        m_pendingTargetScreen = screenName;
        m_pendingTargetEditsLayout = false;
        Q_EMIT targetScreenChangeRequiresConfirmation(screenName);
        return;
    }

    applyTargetScreen(screenName);
}

void EditorController::confirmPendingTargetScreen()
{
    if (!m_pendingTargetScreen) {
        return;
    }

    // Clear before applying: applyTargetScreen loads a layout, which re-enters
    // enough of the controller that leaving the pending screen set would let a
    // second confirm apply it twice.
    const QString screenName = *std::exchange(m_pendingTargetScreen, std::nullopt);
    const bool editsLayout = std::exchange(m_pendingTargetEditsLayout, false);
    // A same-screen confirm is only a no-op for an ordinary switch; the
    // forced launch shape still has a mode flip and a load to perform.
    if (screenName == m_targetScreen && !editsLayout) {
        return;
    }
    applyTargetScreen(screenName, editsLayout);
}

void EditorController::cancelPendingTargetScreen()
{
    m_pendingTargetScreen.reset();
    m_pendingTargetEditsLayout = false;
}

void EditorController::dropPendingTargetScreen()
{
    const bool wasParked = m_pendingTargetScreen.has_value();
    m_pendingTargetScreen.reset();
    m_pendingTargetEditsLayout = false;
    if (wasParked) {
        Q_EMIT pendingTargetScreenDropped();
    }
}

void EditorController::applyLaunch(const PendingLaunch& launch)
{
    // A parked import is not a launch shape; it only borrows the launch
    // prompt, so once answered it runs the import and nothing else.
    if (!launch.importPath.isEmpty()) {
        importLayoutNow(launch.importPath);
        return;
    }

    // The screen is applied with setTargetScreenDirect on every path that
    // loads or creates its own object (both template shapes, --new and
    // --layout): setTargetScreen would load the SCREEN's assigned layout,
    // and the caller is about to put its own over the top.
    // Preview mode is set unconditionally so state from a previous forwarded
    // launch cannot leak into a later non-preview launch on the same instance.
    auto switchScreen = [this](const QString& id, bool loadAssignedLayout) {
        if (id.isEmpty() || m_targetScreen == id) {
            return;
        }
        if (loadAssignedLayout) {
            setTargetScreen(id);
        } else {
            setTargetScreenDirect(id);
        }
    };

    // Restore the screen context a failed load stranded: the switch ran
    // before the load (the load needs the target screen for per-screen
    // geometry), so on failure the still-loaded previous session gets its
    // screen and, through setTargetScreenDirect, its reference size back.
    const auto restoreScreenOnFailure = [this](const QString& prevScreen) {
        if (m_targetScreen == prevScreen) {
            return;
        }
        setTargetScreenDirect(prevScreen);
    };

    if (launch.newTemplate) {
        // Template shapes first: they never carry preview (templates have no
        // read-only rendering) and switch screens without loading a layout.
        setPreviewMode(false);
        switchScreen(launch.screenId, /*loadAssignedLayout*/ false);
        createNewScrollingTemplate();
    } else if (!launch.templateId.isEmpty()) {
        // Preview drops only once the template actually loaded, matching
        // the layoutId branch's failed-load-leaves-the-session contract.
        const QString prevScreen = m_targetScreen;
        switchScreen(launch.screenId, /*loadAssignedLayout*/ false);
        loadScrollingTemplateInternal(launch.templateId, [this, prevScreen, restoreScreenOnFailure](bool ok) {
            if (ok) {
                setPreviewMode(false);
            } else if (m_layoutId.isEmpty()) {
                // Initial launch named a template that no longer exists, and
                // the failure signal has no receiver yet because the QML
                // engine loads after controller.requestLaunch(). Open the
                // target screen's assigned layout (or a new layout if no
                // screen is targeted) instead of a blank editor.
                if (!m_targetScreen.isEmpty()) {
                    applyTargetScreen(m_targetScreen, /*forceLayoutMode*/ true);
                } else {
                    createNewLayout();
                }
            } else {
                // A live session survives the failed load; put its screen
                // context back.
                restoreScreenOnFailure(prevScreen);
            }
        });
    } else if (launch.createNew) {
        // createNewLayout flips the mode itself once it starts replacing
        // state; no eager flip here, so nothing changes if a future guard
        // makes it refuse.
        setPreviewMode(false);
        switchScreen(launch.screenId, /*loadAssignedLayout*/ false);
        createNewLayout();
    } else if (!launch.layoutId.isEmpty()) {
        // Switch screen first (direct, no auto-load) so loadLayout resolves
        // per-screen geometry and virtual-screen context against the target
        // screen rather than whatever was current before the forward.
        const QString prevScreen = m_targetScreen;
        const bool preview = launch.preview || PhosphorLayout::LayoutId::isAutotile(launch.layoutId);
        switchScreen(launch.screenId, /*loadAssignedLayout*/ false);
        loadLayoutInternal(launch.layoutId, [this, prevScreen, preview, restoreScreenOnFailure](bool ok) {
            if (ok) {
                setPreviewMode(preview);
            } else if (m_layoutId.isEmpty()) {
                // Initial launch named a layout that no longer exists, matching
                // the --template branch above: fall back to the target screen's
                // assigned layout (or a new layout if no screen is targeted).
                if (!m_targetScreen.isEmpty()) {
                    applyTargetScreen(m_targetScreen, /*forceLayoutMode*/ true);
                } else {
                    createNewLayout();
                }
            } else {
                restoreScreenOnFailure(prevScreen);
            }
        });
    } else {
        // Plain screen shape edits that screen's assigned LAYOUT.
        const QString target = launch.screenId.isEmpty() ? m_targetScreen : launch.screenId;
        if (target.isEmpty()) {
            if (m_layoutId.isEmpty() && !m_previewMode && m_editorMode != ModeScrollingTemplate) {
                createNewLayout();
            }
            return;
        }
        const auto continuePlainScreen = [this, target]() {
            if (m_hasUnsavedChanges) {
                m_pendingTargetScreen = target;
                m_pendingTargetEditsLayout = true;
                Q_EMIT targetScreenChangeRequiresConfirmation(target);
                return;
            }
            applyTargetScreen(target, /*forceLayoutMode*/ true);
        };
        const bool leavesSpecialMode = m_editorMode == ModeScrollingTemplate || m_previewMode;
        if (target == m_targetScreen && !leavesSpecialMode) {
            const quint64 checkGen = ++m_launchCheckGen;
            if (!m_layoutService) {
                if (m_isNewLayout) {
                    return;
                }
                continuePlainScreen();
                return;
            }
            runWhenIpcSettled([this, checkGen, target, continuePlainScreen]() {
                if (checkGen != m_launchCheckGen || !m_layoutService) {
                    return;
                }
                m_layoutService->getLayoutIdForScreen(
                    target, this, [this, checkGen, continuePlainScreen](const QString& assigned) {
                        if (checkGen != m_launchCheckGen) {
                            return;
                        }
                        const bool editingAssigned = assigned.isEmpty()
                            ? m_isNewLayout
                            : (assigned == m_layoutId
                               || (!QUuid::fromString(assigned).isNull()
                                   && QUuid::fromString(assigned) == QUuid::fromString(m_layoutId)));
                        if (editingAssigned) {
                            return;
                        }
                        continuePlainScreen();
                    });
            });
            return;
        }
        continuePlainScreen();
    }
}

void EditorController::requestLaunch(const QString& screenId, const QString& layoutId, bool createNew, bool preview,
                                     const QString& templateId, bool newTemplate)
{
    const PendingLaunch launch{screenId, layoutId, createNew, preview, templateId, newTemplate, /*importPath*/ {}};

    // createNewLayout() and loadLayout() replace what is loaded outright, with
    // no confirmation of their own, so with edits in flight they silently
    // destroy the user's work. Those two shapes get parked and the UI asks.
    //
    // The remaining shape (a screen with no layout named) is deliberately NOT
    // parked here. Its applyLaunch branch parks on the screen prompt itself
    // when edits are in flight, and double-gating it would prompt twice: the
    // answer to this prompt reaches applyLaunch with the edits still unsaved
    // — Discard here means "go anyway", not "revert the layout" — so that
    // branch would see a dirty controller and park a second time.
    // The template shapes replace the loaded object outright too, so they
    // take the same parking gate.
    const bool replacesLayoutOutright = createNew || !layoutId.isEmpty() || newTemplate || !templateId.isEmpty();
    if (m_hasUnsavedChanges && replacesLayoutOutright) {
        m_pendingLaunch = launch;
        Q_EMIT launchRequestRequiresConfirmation();
        return;
    }

    applyLaunch(launch);
}

void EditorController::confirmPendingLaunch()
{
    if (!m_pendingLaunch) {
        return;
    }

    // Clear before applying, for the same re-entrancy reason as
    // confirmPendingTargetScreen: applyLaunch loads a layout.
    const PendingLaunch launch = *std::exchange(m_pendingLaunch, std::nullopt);
    applyLaunch(launch);
}

void EditorController::cancelPendingLaunch()
{
    m_pendingLaunch.reset();
}

namespace {

/// Plan for where/how to show the editor window. Computed from the target
/// screen + virtual screen rect, then applied via a single code path whether
/// the window is visible or not, virtual-screen or physical.
struct EditorWindowPlan
{
    QScreen* screen = nullptr; ///< Physical QScreen to map onto.
    QRect geometry; ///< Absolute geometry to set before showing.
    bool fullScreen = false; ///< true → showFullScreen(); false → show() (used for VS region).
    bool frameless = false; ///< true → Qt::FramelessWindowHint (used for VS region).

    bool isValid() const
    {
        return screen != nullptr;
    }
};

/// Apply the computed plan to a window and present it. Used as the "apply
/// geometry then show" lambda inside both the deferred (visible → destroy-and-
/// remap) and direct (hidden → apply immediately) paths.
void applyEditorWindowPlan(QQuickWindow* win, const EditorWindowPlan& plan)
{
    win->setFlag(Qt::FramelessWindowHint, plan.frameless);
    win->setScreen(plan.screen);
    win->setGeometry(plan.geometry);
    if (plan.fullScreen) {
        win->showFullScreen();
    } else {
        win->show();
    }
}

void raiseWindowWithActivationToken(QQuickWindow* win, const QString& activationToken)
{
    const QByteArray token = activationToken.toUtf8();
    if (!token.isEmpty()) {
        qputenv("XDG_ACTIVATION_TOKEN", token);
    }
    win->raise();
    win->requestActivate();
    if (!token.isEmpty()) {
        qunsetenv("XDG_ACTIVATION_TOKEN");
    }
}

} // anonymous namespace

void EditorController::showFullScreenOnTargetScreen(QQuickWindow* window)
{
    if (!window) {
        return;
    }

    // Every call supersedes a remap an earlier call deferred: two target
    // changes in one event-loop pass (a launch switch and its restore after
    // a failed load) would otherwise run both remaps in order and leave the
    // window on the first target. The stamp also lets the same-state early
    // return below trust window->screen(), which a still-queued remap would
    // be about to change.
    const quint64 generation = ++m_windowPlanGeneration;
    m_pendingWindowRemap = false;

    // No target screen -> plain fullscreen on whatever output Qt picks.
    if (m_targetScreen.isEmpty()) {
        const QString token = std::exchange(m_pendingActivationToken, QString());
        window->showFullScreen();
        if (!token.isEmpty()) {
            raiseWindowWithActivationToken(window, token);
        }
        return;
    }

    // Build a single plan covering both the virtual-screen (frameless, sized
    // to VS region) and physical-screen (full monitor) cases.
    EditorWindowPlan plan;
    if (m_virtualScreenRect.isValid()) {
        const QString physId = PhosphorIdentity::VirtualScreenId::extractPhysicalId(m_targetScreen);
        if (QScreen* physScreen = PhosphorScreens::ScreenIdentity::findByIdOrName(physId)) {
            plan.screen = physScreen;
            // Absolute VS coordinates = physical screen origin + VS offset.
            plan.geometry =
                QRect(physScreen->geometry().topLeft() + m_virtualScreenRect.topLeft(), m_virtualScreenRect.size());
            plan.fullScreen = false;
            plan.frameless = true;
        }
    }
    if (!plan.isValid()) {
        // Physical-screen path, full geometry. A virtual screen whose
        // geometry the daemon could not give resolves to its physical
        // monitor here too, so the window at least lands on the right output.
        if (QScreen* screen = PhosphorScreens::ScreenIdentity::findByIdOrName(m_targetScreen)) {
            plan.screen = screen;
            plan.geometry = screen->geometry();
            plan.fullScreen = true;
            plan.frameless = false;
        }
    }
    if (!plan.isValid()) {
        // Unknown target -> fall back to plain fullscreen.
        const QString token = std::exchange(m_pendingActivationToken, QString());
        window->setFlag(Qt::FramelessWindowHint, false);
        window->showFullScreen();
        if (!token.isEmpty()) {
            raiseWindowWithActivationToken(window, token);
        }
        return;
    }

    qCDebug(lcEditor) << "Editor window plan — screen:" << plan.screen->name() << "geometry:" << plan.geometry
                      << "fullScreen:" << plan.fullScreen << "frameless:" << plan.frameless;

    // Already shown the way the plan asks -> raise only if a superseded remap
    // left a staged activation token. Same screen alone is not enough because
    // virtual screens share the physical QScreen and differ in geometry and
    // window flags.
    const bool shownAsPlanned = plan.fullScreen
        ? window->visibility() == QWindow::FullScreen
        : (window->visibility() != QWindow::FullScreen && window->geometry() == plan.geometry
           && window->flags().testFlag(Qt::FramelessWindowHint) == plan.frameless);
    if (window->screen() == plan.screen && shownAsPlanned && window->isVisible() && window->isExposed()) {
        const QString token = std::exchange(m_pendingActivationToken, QString());
        if (!token.isEmpty()) {
            raiseWindowWithActivationToken(window, token);
        }
        return;
    }

    // Visible but needs relayout (screen switch or VS/physical toggle): Wayland
    // binds wl_output at surface-creation time, so we must destroy the native
    // window and let Qt recreate it with the new output. Defer to the next
    // event-loop tick so we do not tear down the platform surface mid-dispatch.
    if (window->isVisible()) {
        m_pendingWindowRemap = true;
        QPointer<QQuickWindow> safeWindow(window);
        QPointer<EditorController> self(this);
        QTimer::singleShot(0, window, [safeWindow, self, plan, generation]() {
            if (!self || generation != self->m_windowPlanGeneration) {
                return;
            }
            self->m_pendingWindowRemap = false;
            const QString token = std::exchange(self->m_pendingActivationToken, QString());
            if (!safeWindow || !plan.screen) {
                return;
            }
            safeWindow->destroy();
            // Set XDG_ACTIVATION_TOKEN before recreating the surface so Qt
            // Wayland activates the new surface on the target output.
            const QByteArray tokenBytes = token.toUtf8();
            if (!tokenBytes.isEmpty()) {
                qputenv("XDG_ACTIVATION_TOKEN", tokenBytes);
            }
            applyEditorWindowPlan(safeWindow.data(), plan);
            safeWindow->raise();
            safeWindow->requestActivate();
            if (!tokenBytes.isEmpty()) {
                qunsetenv("XDG_ACTIVATION_TOKEN");
            }
        });
        return;
    }

    // Not yet visible -> apply directly, no remap needed.
    const QString token = std::exchange(m_pendingActivationToken, QString());
    const QByteArray tokenBytes = token.toUtf8();
    if (!tokenBytes.isEmpty()) {
        qputenv("XDG_ACTIVATION_TOKEN", tokenBytes);
    }
    applyEditorWindowPlan(window, plan);
    if (!tokenBytes.isEmpty()) {
        window->raise();
        window->requestActivate();
        qunsetenv("XDG_ACTIVATION_TOKEN");
    }
}

void EditorController::setTargetScreenDirect(const QString& screenName)
{
    // Swaps the target without loading that screen's layout. The callers are
    // a launch that loads its own layout or template over the top, the
    // restore of a stranded session's screen after a failed load, and a
    // screen switch in template mode (templates are screen-portable).
    if (m_targetScreen == screenName) {
        return;
    }
    const QSize previous = targetScreenSize();
    m_targetScreen = screenName;

    cacheVirtualScreenGeometry(screenName);
    m_targetScreenScale = 0.0;
    m_targetScreenPixelSize = QSize();
    if (m_fixedGeometryInDevicePixels) {
        ensureTargetScreenScale();
    }

    Q_EMIT targetScreenChanged();
    refreshUsableAreaInsets();
    republishTargetScreenSize(previous);
}

void EditorController::refreshTargetScreenGeometry()
{
    const QSize previous = targetScreenSize();
    cacheVirtualScreenGeometry(m_targetScreen);
    m_targetScreenScale = 0.0;
    m_targetScreenPixelSize = QSize();
    if (m_fixedGeometryInDevicePixels) {
        ensureTargetScreenScale();
    }
    // Async: setInsets and refreshScreensFromIpc republish when replies land.
    refreshUsableAreaInsets();
    republishTargetScreenSize(previous);
    refreshScreensFromIpc();
}

// ---------------------------------------------------------------------------
// Group 2 - Layout lifecycle
// ---------------------------------------------------------------------------

/**
 * @brief Creates a new empty layout
 *
 * Generates a new layout ID and initializes an empty layout.
 * Emits signals to notify QML of the new layout state.
 */
void EditorController::createNewLayout()
{
    cancelInFlightSave();
    setLoading(false);
    ++m_loadGen;
    ++m_launchCheckGen;
    ++m_editRevision;
    // Editing a layout, whatever mode the editor was in before.
    setEditorModeInternal(ModeLayout);
    // The mode setter drops a parked screen switch only on a genuine mode
    // change, and this call commonly runs in layout mode already, so a park
    // answering for the layout being replaced would otherwise outlive it.
    dropPendingTargetScreen();

    // Drop any commands from the previous session: this call commonly runs
    // with the mode ALREADY ModeLayout (the new-layout button, the
    // no-assigned-layout branch), so the flip above cannot be relied on to
    // have discarded anything, and a stale template or layout command would
    // apply invisible state onto the fresh layout on Ctrl+Z. loadLayout
    // clears identically once its payload resolves.
    if (m_undoController) {
        m_undoController->clear();
    }

    // QML normalizes against the screen geometry setTargetScreen already
    // cached, so no IPC round-trip is needed.
    const QSize prevSize = targetScreenSize();

    m_layoutId = QUuid::createUuid().toString();
    m_layoutName = PhosphorI18n::tr("New Layout");
    if (m_zoneManager) {
        m_zoneManager->clearAllZones();
    }
    m_selectedZoneId.clear();
    m_selectedZoneIds.clear();
    m_isNewLayout = true;
    m_hasUnsavedChanges = true;

    // Reset per-layout gap overrides (-1 = use global). Signals are emitted
    // together with the other layout signals below.
    m_gaps->resetOverrides();
    m_overlayDisplayMode = -1;
    m_useFullScreenGeometry = false;
    const bool oldFixedUnit = std::exchange(m_fixedGeometryInDevicePixels, false);
    m_aspectRatioClass = 0;

    // Publish the screen-derived reference size if it moved: the previous
    // layout counted its fixed sizes in device pixels or covered the full
    // screen, either of which the reset above undoes, or setTargetScreen
    // deferred the emission to us.
    const QSize newSize = targetScreenSize();
    if (newSize != prevSize) {
        Q_EMIT targetScreenSizeChanged();
    }
    m_zoneManager->setReferenceScreenSize(newSize);

    // The visibility allow-lists are per-layout state like everything else
    // reset above, and saveLayout serializes them unconditionally. Left alone,
    // a New Layout started from one restricted to a single screen, desktop or
    // activity inherited those restrictions and saved them into the new
    // layout, which then did not appear anywhere the user had not thought to
    // look. The emits matter as much as the clear: VisibilitySettingsDialog
    // re-derives its checkboxes only from these three signals, so clearing
    // without emitting would leave the dialog showing the inherited lists.
    m_allowedScreens.clear();
    m_allowedDesktopsInt.clear();
    m_allowedActivities.clear();

    ++m_zonesVersion;
    Q_EMIT layoutIdChanged();
    Q_EMIT layoutNameChanged();
    Q_EMIT zonesChanged();
    Q_EMIT selectedZoneIdChanged();
    Q_EMIT selectedZoneIdsChanged();
    Q_EMIT hasUnsavedChangesChanged();
    m_gaps->emitOverrideSignals();
    Q_EMIT overlayDisplayModeChanged();
    Q_EMIT useFullScreenGeometryChanged();
    if (oldFixedUnit) {
        Q_EMIT fixedGeometryInDevicePixelsChanged();
    }
    Q_EMIT aspectRatioClassChanged();
    Q_EMIT allowedScreensChanged();
    Q_EMIT allowedDesktopsChanged();
    Q_EMIT allowedActivitiesChanged();
}

void EditorController::syncDaemonDesktops()
{
    if (!m_ipcClient || !m_ipcClient->isConnected()) {
        return;
    }
    const quint64 gen = ++m_desktopsRequestGen;
    m_ipcClient->call(PhosphorPlacementIpc::Target::Desktops, QLatin1StringView("list"), QJsonArray{}, this,
                      [this, gen](const PhosphorIpc::IpcReply& reply) {
                          if (gen != m_desktopsRequestGen || reply.isError() || !reply.result.isArray()) {
                              return;
                          }
                          const QList<PhosphorPlacementIpc::DesktopInfo> desktops =
                              PhosphorPlacementIpc::listFromJson<PhosphorPlacementIpc::DesktopInfo>(
                                  reply.result.toArray());
                          QStringList names;
                          QStringList ids;
                          names.reserve(desktops.size());
                          ids.reserve(desktops.size());
                          bool hasIds = false;
                          for (const PhosphorPlacementIpc::DesktopInfo& info : desktops) {
                              names.append(info.name);
                              ids.append(info.id);
                              if (!info.id.isEmpty()) {
                                  hasIds = true;
                              }
                          }
                          const int count = desktops.isEmpty() ? 1 : static_cast<int>(desktops.size());
                          if (m_virtualDesktopCount != count) {
                              m_virtualDesktopCount = count;
                              Q_EMIT virtualDesktopCountChanged();
                          }
                          onDaemonDesktopNamesChanged(names);
                          if (hasIds) {
                              onDaemonDesktopIdsChanged(ids);
                          }
                      });
}

void EditorController::syncDaemonActivities()
{
    if (!m_ipcClient || !m_ipcClient->isConnected()) {
        return;
    }
    const quint64 gen = ++m_activitiesRequestGen;
    m_ipcClient->call(PhosphorPlacementIpc::Target::Desktops, QLatin1StringView("activities"), QJsonArray{}, this,
                      [this, gen](const PhosphorIpc::IpcReply& reply) {
                          if (gen != m_activitiesRequestGen || reply.isError() || !reply.result.isObject()) {
                              return;
                          }
                          const auto list = PhosphorPlacementIpc::ActivityList::fromJson(reply.result.toObject());
                          if (!list) {
                              return;
                          }
                          QVariantList activities;
                          activities.reserve(list->activities.size());
                          for (const PhosphorPlacementIpc::ActivityInfo& info : list->activities) {
                              activities.append(QVariantMap{
                                  {QStringLiteral("id"), info.id},
                                  {QStringLiteral("name"), info.name},
                                  {QStringLiteral("icon"), info.icon},
                              });
                          }
                          if (m_activitiesAvailable != list->available) {
                              m_activitiesAvailable = list->available;
                              Q_EMIT activitiesAvailableChanged();
                          }
                          if (m_availableActivities != activities) {
                              m_availableActivities = activities;
                              Q_EMIT availableActivitiesChanged();
                          }
                      });
}

void EditorController::loadLayout(const QString& layoutId)
{
    loadLayoutInternal(layoutId, {});
}

void EditorController::loadLayoutInternal(const QString& layoutId, std::function<void(bool)> onComplete)
{
    if (layoutId.isEmpty()) {
        Q_EMIT layoutLoadFailed(PhosphorI18n::tr("Layout ID cannot be empty"));
        if (onComplete) {
            onComplete(false);
        }
        return;
    }

    if (!m_layoutService) {
        Q_EMIT layoutLoadFailed(PhosphorI18n::tr("Layout service not initialized"));
        if (onComplete) {
            onComplete(false);
        }
        return;
    }

    // Try the in-process PhosphorZones::LayoutRegistry first — opens the editor
    // instantly even when the daemon is down or starting up.
    QString jsonLayout;
    if (m_localLayoutManager) {
        const QUuid uuid = QUuid::fromString(layoutId);
        if (!uuid.isNull()) {
            if (PhosphorZones::Layout* layout = m_localLayoutManager->layoutById(uuid)) {
                jsonLayout = QString::fromUtf8(QJsonDocument(layout->toJson()).toJson());
            }
        }
    }
    if (!jsonLayout.isEmpty()) {
        const bool ok = applyLoadedLayoutJson(jsonLayout, layoutId);
        if (onComplete) {
            onComplete(ok);
        }
        return;
    }

    // Fallback to async placement IPC (just-created in another process or
    // autotile algorithm preview that the local registry cannot produce).
    const quint64 loadGen = ++m_loadGen;
    ++m_launchCheckGen;
    setLoading(true);
    runWhenIpcSettled([this, loadGen, layoutId, onComplete = std::move(onComplete)]() mutable {
        if (loadGen != m_loadGen || !m_layoutService) {
            return;
        }
        m_layoutService->loadLayout(
            layoutId, this, [this, loadGen, layoutId, onComplete = std::move(onComplete)](const QString& fetchedJson) {
                if (loadGen != m_loadGen) {
                    return;
                }
                setLoading(false);
                if (fetchedJson.isEmpty()) {
                    // Error signal already emitted by service
                    if (onComplete) {
                        onComplete(false);
                    }
                    return;
                }
                const bool ok = applyLoadedLayoutJson(fetchedJson, layoutId);
                if (onComplete) {
                    onComplete(ok);
                }
            });
    });
}

bool EditorController::applyLoadedLayoutJson(const QString& jsonLayout, const QString& layoutId)
{
    QJsonDocument doc = QJsonDocument::fromJson(jsonLayout.toUtf8());
    if (doc.isNull() || !doc.isObject()) {
        Q_EMIT layoutLoadFailed(PhosphorI18n::tr("Invalid layout data format"));
        qCWarning(lcEditor) << "Invalid JSON for layout" << layoutId;
        return false;
    }

    cancelInFlightSave();
    setLoading(false);
    ++m_loadGen;
    ++m_launchCheckGen;
    ++m_editRevision;

    // Only flip modes once the payload resolved — a failed load leaves the
    // current editing MODE (template or layout) untouched. Screen context a
    // launch switched before calling in is the caller's to restore; see
    // applyLaunch's restoreScreenOnFailure.
    setEditorModeInternal(ModeLayout);
    // Same-mode replacement: see createNewLayout.
    dropPendingTargetScreen();

    QJsonObject layoutObj = doc.object();
    m_layoutId = layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Id)].toString();
    m_layoutName = layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Name)].toString();

    // Resolve the final reference size before building zones. The editor
    // canvas fills the area zones occupy on the live screen, and EditorZone
    // scales each fixed zone by targetScreenSize (fixedPixels /
    // targetScreenSize.width * canvasWidth), so the reference MUST share that
    // area's aspect ratio or fixed zones stretch. The raw fixed-zone bounding
    // box is the wrong reference whenever the zones don't span the full
    // screen — a 16:9 layout whose fixed zones only reach 2560px wide yields
    // a 2560x2160 bbox and renders 1.5x too wide (discussion #593).
    //
    // That holds when the zones overflow the area too: the reference stays
    // the live area, and the overflowing zones draw past the canvas edge just
    // as the daemon clips them at the screen edge. Pinning the reference to
    // the overflow instead shrank the whole layout to fit the canvas, which
    // showed a layout the daemon never produces and broke the 1:1 canvas of
    // fullscreen editing (issue #1167).
    const QSize prevSize = targetScreenSize();
    // The unit of the fixed numbers and the area they are laid out in go
    // first, since the reference is measured in them. Their change signals
    // go out with the other per-layout flags below.
    const bool oldFixedUnit = m_fixedGeometryInDevicePixels;
    m_fixedGeometryInDevicePixels =
        layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::FixedGeometryInDevicePixels)].toBool(false);
    if (m_fixedGeometryInDevicePixels) {
        ensureTargetScreenScale();
    }
    const bool oldUseFullScreen = m_useFullScreenGeometry;
    m_useFullScreenGeometry =
        layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::UseFullScreenGeometry)].toBool(false);
    const QSize newSize = targetScreenSize();
    if (newSize != prevSize) {
        // Publish the new reference size *before* setZones below so the
        // QML Repeater's delegate creation sees the correct dimensions on
        // first sync (otherwise zones jump to recomputed positions).
        Q_EMIT targetScreenSizeChanged();
    }
    m_zoneManager->setReferenceScreenSize(newSize);

    // Parse zones
    QVariantList zones;
    QJsonArray zonesArray = layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Zones)].toArray();
    for (const QJsonValue& zoneVal : zonesArray) {
        QJsonObject zoneObj = zoneVal.toObject();
        QVariantMap zone;

        zone[::PhosphorZones::ZoneJsonKeys::Id] = zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Id)].toString();
        zone[::PhosphorZones::ZoneJsonKeys::Name] =
            zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Name)].toString();
        zone[::PhosphorZones::ZoneJsonKeys::ZoneNumber] =
            zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::ZoneNumber)].toInt();

        QJsonObject relGeo = zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::RelativeGeometry)].toObject();
        zone[::PhosphorZones::ZoneJsonKeys::X] = relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::X)].toDouble();
        zone[::PhosphorZones::ZoneJsonKeys::Y] = relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Y)].toDouble();
        zone[::PhosphorZones::ZoneJsonKeys::Width] =
            relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Width)].toDouble();
        zone[::PhosphorZones::ZoneJsonKeys::Height] =
            relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Height)].toDouble();

        // Geometry mode (default: Relative = 0)
        int geoMode = zoneObj.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::GeometryMode))
            ? zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::GeometryMode)].toInt()
            : 0;
        zone[::PhosphorZones::ZoneJsonKeys::GeometryMode] = geoMode;

        if (geoMode == static_cast<int>(PhosphorZones::ZoneGeometryMode::Fixed)
            && zoneObj.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::FixedGeometry))) {
            QJsonObject fixedGeo = zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::FixedGeometry)].toObject();
            zone[::PhosphorZones::ZoneJsonKeys::FixedX] =
                fixedGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::X)].toDouble();
            zone[::PhosphorZones::ZoneJsonKeys::FixedY] =
                fixedGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Y)].toDouble();
            zone[::PhosphorZones::ZoneJsonKeys::FixedWidth] =
                fixedGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Width)].toDouble();
            zone[::PhosphorZones::ZoneJsonKeys::FixedHeight] =
                fixedGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Height)].toDouble();
            // The relative copy the file carries was normalized against
            // whatever reference its writer had (the daemon's last screen,
            // clamped to 0–1). Derive it from the pixels against the reference
            // published above instead, as the unit toggle and every fixed
            // edit do, so the snapping, fill and divider math that reads the
            // relative copy sees where the zone is actually drawn.
            m_zoneManager->syncRelativeFromFixed(zone);
        }

        // Appearance
        QJsonObject appearance = zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Appearance)].toObject();
        zone[::PhosphorZones::ZoneJsonKeys::HighlightColor] =
            appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::HighlightColor)].toString();
        zone[::PhosphorZones::ZoneJsonKeys::InactiveColor] =
            appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::InactiveColor)].toString();
        zone[::PhosphorZones::ZoneJsonKeys::BorderColor] =
            appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::BorderColor)].toString();
        // Load all appearance properties with defaults if missing
        zone[::PhosphorZones::ZoneJsonKeys::ActiveOpacity] =
            appearance.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::ActiveOpacity))
            ? appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::ActiveOpacity)].toDouble()
            : ::PhosphorZones::ZoneDefaults::Opacity;
        zone[::PhosphorZones::ZoneJsonKeys::InactiveOpacity] =
            appearance.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::InactiveOpacity))
            ? appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::InactiveOpacity)].toDouble()
            : ::PhosphorZones::ZoneDefaults::InactiveOpacity;
        zone[::PhosphorZones::ZoneJsonKeys::BorderWidth] =
            appearance.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::BorderWidth))
            ? appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::BorderWidth)].toInt()
            : ::PhosphorZones::ZoneDefaults::BorderWidth;
        zone[::PhosphorZones::ZoneJsonKeys::BorderRadius] =
            appearance.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::BorderRadius))
            ? appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::BorderRadius)].toInt()
            : ::PhosphorZones::ZoneDefaults::BorderRadius;
        bool useCustomColorsValue = appearance.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::UseCustomColors))
            ? appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::UseCustomColors)].toBool()
            : false;
        zone[QLatin1String(::PhosphorZones::ZoneJsonKeys::UseCustomColors)] = useCustomColorsValue;

        // Per-zone overlay display mode override (-1 = use layout/global)
        zone[::PhosphorZones::ZoneJsonKeys::OverlayDisplayMode] =
            appearance.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::OverlayDisplayMode))
            ? appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::OverlayDisplayMode)].toInt(-1)
            : -1;

        zones.append(zone);
    }

    m_zoneManager->setZones(zones);

    // Load visibility filtering allow-lists
    PhosphorZones::LayoutUtils::deserializeAllowLists(layoutObj, m_allowedScreens, m_allowedDesktopsInt,
                                                      m_allowedActivities);

    // Refresh desktops, activities, and available screens asynchronously so
    // the visibility dialog stays current without blocking the GUI thread.
    syncDaemonDesktops();
    syncDaemonActivities();
    refreshAvailableScreens();

    // Load per-layout gap overrides (-1 = use global setting). The gap
    // sub-model reads the keys and emits its own change signals.
    m_gaps->loadFromJson(layoutObj);
    int oldAspectRatioClass = m_aspectRatioClass;
    // fromJsonValue accepts the canonical string from Layout::toJson and the int
    // from an editor save round-trip, and maps a missing key to Any.
    m_aspectRatioClass = static_cast<int>(PhosphorLayout::ScreenClassification::fromJsonValue(
        layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::AspectRatioClassKey)]));
    int oldOverlayDisplayMode = m_overlayDisplayMode;
    m_overlayDisplayMode = layoutObj.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::OverlayDisplayMode))
        ? layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::OverlayDisplayMode)].toInt(-1)
        : -1;

    m_selectedZoneId.clear();
    m_selectedZoneIds.clear();
    m_isNewLayout = false;
    m_hasUnsavedChanges = false;

    // Clear undo stack when loading a layout
    if (m_undoController) {
        m_undoController->clear();
    }

    ++m_zonesVersion;
    Q_EMIT layoutIdChanged();
    Q_EMIT layoutNameChanged();
    Q_EMIT zonesChanged();
    Q_EMIT selectedZoneIdChanged();
    Q_EMIT selectedZoneIdsChanged();
    Q_EMIT hasUnsavedChangesChanged();

    // Gap change signals were emitted inside EditorGapsModel::loadFromJson above.
    if (m_useFullScreenGeometry != oldUseFullScreen) {
        Q_EMIT useFullScreenGeometryChanged();
    }
    if (m_fixedGeometryInDevicePixels != oldFixedUnit) {
        Q_EMIT fixedGeometryInDevicePixelsChanged();
    }
    if (m_aspectRatioClass != oldAspectRatioClass) {
        Q_EMIT aspectRatioClassChanged();
    }
    if (m_overlayDisplayMode != oldOverlayDisplayMode) {
        Q_EMIT overlayDisplayModeChanged();
    }

    // Emit visibility filtering signals
    Q_EMIT allowedScreensChanged();
    Q_EMIT allowedDesktopsChanged();
    Q_EMIT allowedActivitiesChanged();
    Q_EMIT virtualDesktopCountChanged();
    Q_EMIT virtualDesktopNamesChanged();
    Q_EMIT activitiesAvailableChanged();
    Q_EMIT availableActivitiesChanged();
    return true;
}

QJsonObject EditorController::currentLayoutJson() const
{
    // Autotile algorithms only accept their per-algorithm setting overrides in
    // layouts.save() (checkAlgorithm rejects modified zone-layout fields such
    // as "zones", "name", geometry flags, and aspectRatioClass with READ_ONLY).
    if (PhosphorLayout::LayoutId::isAutotile(m_layoutId)) {
        QJsonObject layoutObj;
        layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Id)] = m_layoutId;
        m_gaps->writeToJson(layoutObj);
        if (m_overlayDisplayMode >= 0) {
            layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::OverlayDisplayMode)] = m_overlayDisplayMode;
        }
        PhosphorZones::LayoutUtils::serializeAllowLists(layoutObj, m_allowedScreens, m_allowedDesktopsInt,
                                                        m_allowedActivities);
        return layoutObj;
    }

    QJsonObject layoutObj;
    layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Id)] = m_layoutId;
    layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Name)] = clampName(m_layoutName.trimmed());

    QJsonArray zonesArray;
    QVariantList zones = m_zoneManager->zones();
    for (const QVariant& zoneVar : zones) {
        QVariantMap zone = zoneVar.toMap();
        QJsonObject zoneObj;

        zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Id)] = zone[::PhosphorZones::ZoneJsonKeys::Id].toString();
        zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Name)] =
            clampName(zone[::PhosphorZones::ZoneJsonKeys::Name].toString());
        zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::ZoneNumber)] =
            zone[::PhosphorZones::ZoneJsonKeys::ZoneNumber].toInt();

        // Clamped to 0–1, the range the key is defined over, as Zone::toJson
        // does. A relative zone is already inside it, but a fixed zone's
        // relative copy is derived from its pixels and runs past 1 when the
        // zone overflows the reference (a duplicate offset past the edge),
        // and the daemon's schema gate rejects the whole save for that. The
        // fixed rect below round-trips untouched, so the clamp only bounds
        // the derived hint.
        QJsonObject relGeo;
        relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::X)] =
            qBound(0.0, zone[::PhosphorZones::ZoneJsonKeys::X].toDouble(), 1.0);
        relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Y)] =
            qBound(0.0, zone[::PhosphorZones::ZoneJsonKeys::Y].toDouble(), 1.0);
        relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Width)] =
            qBound(0.0, zone[::PhosphorZones::ZoneJsonKeys::Width].toDouble(), 1.0);
        relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Height)] =
            qBound(0.0, zone[::PhosphorZones::ZoneJsonKeys::Height].toDouble(), 1.0);
        zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::RelativeGeometry)] = relGeo;

        // Write geometry mode and fixed geometry when Fixed
        int geoMode = zone.value(::PhosphorZones::ZoneJsonKeys::GeometryMode, 0).toInt();
        if (geoMode == static_cast<int>(PhosphorZones::ZoneGeometryMode::Fixed)) {
            zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::GeometryMode)] = geoMode;
            QJsonObject fixedGeo;
            fixedGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::X)] =
                zone.value(::PhosphorZones::ZoneJsonKeys::FixedX, 0.0).toDouble();
            fixedGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Y)] =
                zone.value(::PhosphorZones::ZoneJsonKeys::FixedY, 0.0).toDouble();
            fixedGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Width)] =
                zone.value(::PhosphorZones::ZoneJsonKeys::FixedWidth, 0.0).toDouble();
            fixedGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Height)] =
                zone.value(::PhosphorZones::ZoneJsonKeys::FixedHeight, 0.0).toDouble();
            zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::FixedGeometry)] = fixedGeo;
        }

        QJsonObject appearance;
        const QString highlightColor = zone[::PhosphorZones::ZoneJsonKeys::HighlightColor].toString();
        if (!highlightColor.isEmpty()) {
            appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::HighlightColor)] = highlightColor;
        }
        const QString inactiveColor = zone[::PhosphorZones::ZoneJsonKeys::InactiveColor].toString();
        if (!inactiveColor.isEmpty()) {
            appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::InactiveColor)] = inactiveColor;
        }
        const QString borderColor = zone[::PhosphorZones::ZoneJsonKeys::BorderColor].toString();
        if (!borderColor.isEmpty()) {
            appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::BorderColor)] = borderColor;
        }
        // Include all appearance properties for persistence
        appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::ActiveOpacity)] =
            zone.contains(::PhosphorZones::ZoneJsonKeys::ActiveOpacity)
            ? zone[::PhosphorZones::ZoneJsonKeys::ActiveOpacity].toDouble()
            : ::PhosphorZones::ZoneDefaults::Opacity;
        appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::InactiveOpacity)] =
            zone.contains(::PhosphorZones::ZoneJsonKeys::InactiveOpacity)
            ? zone[::PhosphorZones::ZoneJsonKeys::InactiveOpacity].toDouble()
            : ::PhosphorZones::ZoneDefaults::InactiveOpacity;
        appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::BorderWidth)] =
            zone.contains(::PhosphorZones::ZoneJsonKeys::BorderWidth)
            ? zone[::PhosphorZones::ZoneJsonKeys::BorderWidth].toInt()
            : ::PhosphorZones::ZoneDefaults::BorderWidth;
        appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::BorderRadius)] =
            zone.contains(::PhosphorZones::ZoneJsonKeys::BorderRadius)
            ? zone[::PhosphorZones::ZoneJsonKeys::BorderRadius].toInt()
            : ::PhosphorZones::ZoneDefaults::BorderRadius;
        appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::UseCustomColors)] =
            zone.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::UseCustomColors))
            ? zone[QLatin1String(::PhosphorZones::ZoneJsonKeys::UseCustomColors)].toBool()
            : false;
        // Per-zone overlay display mode override (only if set)
        int zoneOverlayMode = zone.value(::PhosphorZones::ZoneJsonKeys::OverlayDisplayMode, -1).toInt();
        if (zoneOverlayMode >= 0) {
            appearance[QLatin1String(::PhosphorZones::ZoneJsonKeys::OverlayDisplayMode)] = zoneOverlayMode;
        }
        zoneObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Appearance)] = appearance;

        zonesArray.append(zoneObj);
    }
    layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::Zones)] = zonesArray;

    // Include per-layout gap overrides (only the ones actually set)
    m_gaps->writeToJson(layoutObj);

    // Include per-layout overlay display mode override (only if set)
    if (m_overlayDisplayMode >= 0) {
        layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::OverlayDisplayMode)] = m_overlayDisplayMode;
    }

    // Include full screen geometry mode (only if enabled)
    if (m_useFullScreenGeometry) {
        layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::UseFullScreenGeometry)] = true;
    }

    // Include the unit of fixed-size zones (only if device pixels)
    if (m_fixedGeometryInDevicePixels) {
        layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::FixedGeometryInDevicePixels)] = true;
    }

    // Include aspect ratio class (only if not Any); layouts.save() accepts
    // either the enum int or canonical string spelling.
    if (m_aspectRatioClass != 0) {
        layoutObj[QLatin1String(::PhosphorZones::ZoneJsonKeys::AspectRatioClassKey)] = m_aspectRatioClass;
    }

    // Include visibility filtering allow-lists (only if non-empty)
    PhosphorZones::LayoutUtils::serializeAllowLists(layoutObj, m_allowedScreens, m_allowedDesktopsInt,
                                                    m_allowedActivities);
    return layoutObj;
}

void EditorController::republishTargetScreenSize(const QSize& previous)
{
    const QSize current = targetScreenSize();
    if (current != previous) {
        Q_EMIT targetScreenSizeChanged();
    }
    // The zone manager may already hold this reference (the loaders publish
    // it themselves before parsing), and re-deriving every fixed zone's
    // relative copy against an unchanged reference only churns signals.
    if (m_zoneManager->referenceScreenSize() != current) {
        m_zoneManager->setReferenceScreenSize(current);
        m_zoneManager->resyncFixedZones();
    }
}

void EditorController::saveLayout()
{
    startSave(PostSaveAction::None);
}

void EditorController::saveAndClose()
{
    startSave(PostSaveAction::Close);
}

void EditorController::saveAndConfirmPendingTargetScreen()
{
    if (m_saving) {
        return;
    }
    // Claim the parked screen now so the prompt's onClosed -> cancelPendingTargetScreen()
    // cannot drop it while the asynchronous IPC save is in flight.
    m_saveTargetScreen = std::exchange(m_pendingTargetScreen, std::nullopt);
    m_saveTargetEditsLayout = std::exchange(m_pendingTargetEditsLayout, false);
    startSave(PostSaveAction::ConfirmTargetScreen);
}

void EditorController::saveAndConfirmPendingLaunch()
{
    if (m_saving) {
        return;
    }
    // Claim the parked launch now so the prompt's onClosed -> cancelPendingLaunch()
    // cannot drop it while the asynchronous IPC save is in flight.
    m_savePendingLaunch = std::exchange(m_pendingLaunch, std::nullopt);
    startSave(PostSaveAction::ConfirmLaunch);
}

void EditorController::finishSave(bool success)
{
    setSaving(false);
    const PostSaveAction action = std::exchange(m_postSaveAction, PostSaveAction::None);
    const std::optional<QString> targetScreen = std::exchange(m_saveTargetScreen, std::nullopt);
    const bool targetEditsLayout = std::exchange(m_saveTargetEditsLayout, false);
    const std::optional<PendingLaunch> pendingLaunch = std::exchange(m_savePendingLaunch, std::nullopt);
    if (!success) {
        return;
    }
    switch (action) {
    case PostSaveAction::None:
        break;
    case PostSaveAction::Close:
        Q_EMIT editorClosed();
        break;
    case PostSaveAction::ConfirmTargetScreen:
        if (targetScreen && (*targetScreen != m_targetScreen || targetEditsLayout)) {
            applyTargetScreen(*targetScreen, targetEditsLayout);
        }
        break;
    case PostSaveAction::ConfirmLaunch:
        if (pendingLaunch) {
            applyLaunch(*pendingLaunch);
        }
        break;
    }
}

void EditorController::startSave(PostSaveAction action)
{
    if (m_saving) {
        return;
    }
    m_postSaveAction = action;
    setSaving(true);
    const quint64 saveGen = ++m_saveGen;
    const quint64 editRevision = m_editRevision;

    if (m_editorMode == ModeScrollingTemplate) {
        saveScrollingTemplateNow(saveGen, editRevision);
        return;
    }

    if (!m_layoutService || !m_zoneManager) {
        Q_EMIT layoutSaveFailed(PhosphorI18n::tr("Services not initialized"));
        finishSave(false);
        return;
    }

    const QString saveName = clampName(m_layoutName.trimmed());
    const bool isAlgorithm = PhosphorLayout::LayoutId::isAutotile(m_layoutId);
    const QJsonObject layoutObj = currentLayoutJson();
    const QString jsonStr = QString::fromUtf8(QJsonDocument(layoutObj).toJson(QJsonDocument::Compact));

    const auto completeLayoutSave = [this, saveGen, editRevision, saveName, isAlgorithm](const QString& savedId,
                                                                                         bool created) {
        if (saveGen != m_saveGen) {
            return;
        }
        if (created) {
            if (m_layoutId != savedId) {
                m_layoutId = savedId;
                Q_EMIT layoutIdChanged();
            }
            m_isNewLayout = false;
        }
        reloadLocalLayouts();
        const bool editedWhileSaving = (m_editRevision != editRevision);
        if (!editedWhileSaving) {
            if (!isAlgorithm && m_layoutName != saveName) {
                m_layoutName = saveName;
                Q_EMIT layoutNameChanged();
            }
            const bool unsavedCleared = m_hasUnsavedChanges;
            m_hasUnsavedChanges = false;
            if (m_undoController) {
                m_undoController->setClean();
            }
            if (unsavedCleared) {
                Q_EMIT hasUnsavedChangesChanged();
            }
            Q_EMIT layoutSaved();
            finishSave(true);
            return;
        }
        // The user made additional edits while the IPC save was in flight:
        // preserve the dirty state and stay on the current document instead of
        // clearing unsaved changes or closing/switching over the new edits.
        if (!m_hasUnsavedChanges) {
            m_hasUnsavedChanges = true;
            Q_EMIT hasUnsavedChangesChanged();
        }
        Q_EMIT layoutSaved();
        finishSave(false);
    };

    if (m_isNewLayout) {
        m_layoutService->createLayout(jsonStr, this, [this, saveGen, completeLayoutSave](const QString& newLayoutId) {
            if (saveGen != m_saveGen) {
                return;
            }
            if (newLayoutId.isEmpty()) {
                finishSave(false);
                return;
            }
            completeLayoutSave(newLayoutId, /*created*/ true);
        });
    } else {
        m_layoutService->updateLayout(jsonStr, this, [this, saveGen, completeLayoutSave](bool success) {
            if (saveGen != m_saveGen) {
                return;
            }
            if (!success) {
                finishSave(false);
                return;
            }
            completeLayoutSave(m_layoutId, /*created*/ false);
        });
    }
}

/**
 * @brief Discards unsaved changes and closes the editor
 *
 * Reloads the layout from the daemon if it's not a new layout,
 * effectively discarding any unsaved changes.
 */
void EditorController::discardChanges()
{
    cancelInFlightSave();
    // The reload results are deliberately ignored: the user asked to
    // discard, so a reload that fails (the object was deleted in another
    // process) changes nothing about the close — the edits were forfeit
    // either way.
    if (!m_isNewLayout && !m_layoutId.isEmpty()) {
        if (m_editorMode == ModeScrollingTemplate) {
            loadScrollingTemplate(m_layoutId);
        } else {
            loadLayout(m_layoutId);
        }
    }
    Q_EMIT editorClosed();
}

// ---------------------------------------------------------------------------
// Group 3 - Import/Export
// ---------------------------------------------------------------------------

void EditorController::importLayout(const QString& filePath)
{
    if (filePath.isEmpty()) {
        Q_EMIT layoutLoadFailed(PhosphorI18n::tr("File path cannot be empty"));
        return;
    }

    // The import loads the imported layout over the current one, so unsaved
    // edits get the same prompt a forwarded launch does, and nothing reaches
    // the daemon until the user answers: a canceled import must not leave a
    // new layout behind in the registry.
    if (m_hasUnsavedChanges) {
        PendingLaunch launch;
        launch.importPath = filePath;
        m_pendingLaunch = launch;
        Q_EMIT launchRequestRequiresConfirmation();
        return;
    }

    importLayoutNow(filePath);
}

void EditorController::importLayoutNow(const QString& filePath)
{
    if (!m_ipcClient) {
        Q_EMIT layoutLoadFailed(PhosphorI18n::tr("Failed to import layout: %1").arg(QStringLiteral("not connected")));
        return;
    }
    const quint64 loadGen = ++m_loadGen;
    ++m_launchCheckGen;
    setLoading(true);
    m_ipcClient->call(
        PhosphorPlacementIpc::Target::Layouts, QLatin1StringView("importFile"), QJsonArray{filePath}, this,
        [this, loadGen, filePath](const PhosphorIpc::IpcReply& reply) {
            if (loadGen != m_loadGen) {
                return;
            }
            setLoading(false);
            if (reply.isError()) {
                if (!reply.fromClient
                    && (reply.errorCode == PhosphorPlacementIpc::Error::FileError
                        || reply.errorCode == QLatin1StringView(PhosphorIpc::ErrorCode::InvalidArg))) {
                    const QString error = PhosphorI18n::tr("That file is not a layout this app can read.");
                    qCWarning(lcEditor) << "importLayout: daemon rejected" << filePath << reply.errorCode
                                        << reply.errorMessage;
                    Q_EMIT layoutLoadFailed(error);
                } else {
                    const QString err = reply.errorMessage.isEmpty() ? reply.errorCode : reply.errorMessage;
                    const QString error = PhosphorI18n::tr("Failed to import layout: %1").arg(err);
                    qCWarning(lcEditor) << error;
                    Q_EMIT layoutLoadFailed(error);
                }
                return;
            }

            const QJsonObject importedObj = reply.result.toObject();
            const QString newLayoutId = importedObj.value(QLatin1String("id")).toString();
            if (!reply.result.isObject() || newLayoutId.isEmpty()) {
                const QString error = PhosphorI18n::tr("That file is not a layout this app can read.");
                qCWarning(lcEditor) << "importLayout: daemon returned empty layout for" << filePath;
                Q_EMIT layoutLoadFailed(error);
                return;
            }

            const QString kind = importedObj.value(QLatin1String("kind")).toString();
            if (kind == PhosphorPlacementIpc::LayoutKind::Template) {
                reloadLocalTemplates();
                loadScrollingTemplate(newLayoutId);
                return;
            }
            reloadLocalLayouts();
            applyLoadedLayoutJson(QString::fromUtf8(QJsonDocument(importedObj).toJson(QJsonDocument::Compact)),
                                  newLayoutId);
        });
}

/**
 * @brief Exports the current layout to a JSON file asynchronously
 * @param filePath Path where the JSON file should be saved
 *
 * Calls the placement IPC layouts.exportFile method to save the current
 * layout to a file. The host exports its saved copy, so a layout with unsaved
 * edits (a new one included) is refused rather than exported without them.
 * Emits layoutExported on success and layoutExportFailed if the export fails.
 */
void EditorController::exportLayout(const QString& filePath)
{
    if (filePath.isEmpty()) {
        Q_EMIT layoutExportFailed(PhosphorI18n::tr("File path cannot be empty"));
        return;
    }

    if (m_layoutId.isEmpty()) {
        Q_EMIT layoutExportFailed(PhosphorI18n::tr("No layout loaded to export"));
        return;
    }

    if (m_isNewLayout || m_hasUnsavedChanges) {
        Q_EMIT layoutExportFailed(PhosphorI18n::tr("Save the layout before exporting it."));
        return;
    }

    if (!m_ipcClient) {
        Q_EMIT layoutExportFailed(PhosphorI18n::tr("Failed to export layout: %1").arg(QStringLiteral("not connected")));
        return;
    }

    const quint64 exportGen = ++m_exportGen;
    m_ipcClient->call(
        PhosphorPlacementIpc::Target::Layouts, QLatin1StringView("exportFile"), QJsonArray{m_layoutId, filePath}, this,
        [this, exportGen, filePath](const PhosphorIpc::IpcReply& reply) {
            if (exportGen != m_exportGen) {
                return;
            }
            if (reply.isError()) {
                if (!reply.fromClient
                    && (reply.errorCode == PhosphorPlacementIpc::Error::FileError
                        || reply.errorCode == QLatin1StringView(PhosphorIpc::ErrorCode::NoLayout)
                        || reply.errorCode == QLatin1StringView(PhosphorIpc::ErrorCode::InvalidArg))) {
                    const QString error =
                        PhosphorI18n::tr("Could not write the export. Check that the folder is writable.");
                    qCWarning(lcEditor) << "exportLayout: daemon could not write" << filePath << reply.errorCode
                                        << reply.errorMessage;
                    Q_EMIT layoutExportFailed(error);
                } else {
                    const QString err = reply.errorMessage.isEmpty() ? reply.errorCode : reply.errorMessage;
                    const QString error = PhosphorI18n::tr("Failed to export layout: %1").arg(err);
                    qCWarning(lcEditor) << error;
                    Q_EMIT layoutExportFailed(error);
                }
                return;
            }
            Q_EMIT layoutExported();
        });
}

} // namespace PlasmaZones
