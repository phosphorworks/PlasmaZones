// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../EditorController.h"
#include "common/plasmazoneslogging.h"
#include "common/engineruntimenamespace.h"
#include "../EditorTemplateModel.h"
#include "../services/EditorIpcClient.h"
#include "../undo/UndoController.h"
#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorEngineRuntime/Constants.h>
#include <PhosphorIpc/IpcProtocol.h>
#include <PhosphorPlacementIpc/Names.h>
#include <PhosphorZones/ScrollingTemplate.h>
#include <PhosphorZones/ScrollingTemplateStore.h>

#include "phosphor_i18n.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <utility>

namespace PlasmaZones {

// ---------------------------------------------------------------------------
// Editing mode
// ---------------------------------------------------------------------------

void EditorController::setEditorModeInternal(int mode)
{
    if (m_editorMode == mode) {
        return;
    }
    m_editorMode = mode;
    // Zone selection is meaningless outside layout mode, and stale selection
    // state would leak into shortcut enablement gates. A multi-zone drag
    // interrupted by a forwarded launch must end too, or its active flag and
    // captured positions outlive the canvas that owned them (the primary
    // zone's own restore is the QML handler's half and is covered by the
    // zone reload every route back into layout mode performs).
    setSelectedZoneIdsDirect({});
    if (m_multiZoneDragActive) {
        endMultiZoneDrag(/*commit*/ false);
    }
    // A parked screen switch answers a question about the PREVIOUS edited
    // object; once the mode changed, applying it later could save or discard
    // the wrong one. Drop it, which also closes the prompt that asked.
    dropPendingTargetScreen();
    // m_pendingLaunch is deliberately NOT dropped here, unlike the park
    // above: a parked launch has its own confirmation dialog whose Confirm
    // applies the launch wholesale (mode included), so it stays meaningful
    // across a mode change — dropping it would strand that open dialog
    // acting on nothing.
    // The rest of the layout session (zones, gap overrides, full-screen flag)
    // deliberately stays loaded when entering template mode: QML gates every
    // reader on the mode, and each route back into layout mode
    // (createNewLayout, loadLayout, the forced plain-screen launch) rebuilds
    // it before anything renders or saves.
    Q_EMIT editorModeChanged();
}

void EditorController::reloadLocalTemplates()
{
    if (m_templateStore) {
        m_templateStore->loadTemplates();
    }
}

// ---------------------------------------------------------------------------
// Template lifecycle
// ---------------------------------------------------------------------------

// Shared session-begin tail for the two template entry points, so the reset
// work and the signal contract are written once.
//
// Signal order is load-bearing: layoutIdChanged fires BEFORE the model reset
// because the strip canvas latches its reload handling (contentX rewind,
// selection clear) on it, and must observe the new identity before the
// columnsChanged the reset emits — otherwise a template loaded over an open
// canvas is mistaken for a column append. The id/name/dirty emissions are
// deliberately unconditional: layoutIdChanged doubles as the reload beacon,
// and a discard that re-loads the SAME id still needs the canvas to rewind.
void EditorController::beginTemplateSession(const QString& id, const QString& name, bool isNew,
                                            const QVariantMap& state, bool isSystem)
{
    cancelInFlightSave();
    setLoading(false);
    ++m_loadGen;
    ++m_launchCheckGen;
    ++m_editRevision;
    setEditorModeInternal(ModeScrollingTemplate);
    // The mode setter drops the parked screen switch only on a genuine mode
    // CHANGE (it early-returns otherwise), so a template loaded over an open
    // template session — the same-mode swap — would keep a park answering
    // for the PREVIOUS template and later save or discard the wrong one.
    // Same rationale as the setter's own clear, applied per session.
    dropPendingTargetScreen();

    // A template counts nothing in pixels, so the device-pixel unit a previous
    // fixed-geometry layout left behind goes. It scales targetScreenSize(),
    // and templatePreviewVertical resolves the Auto axis from whatever that
    // returns. The launch path does not clear it when a template is launched
    // for the SAME screen an editing session already targeted, because
    // applyLaunch's screen switch early-returns when the target is unchanged.
    // Each route back into layout mode reads it again from the layout it
    // loads.
    const QSize previousSize = targetScreenSize();
    const bool oldFixedUnit = std::exchange(m_fixedGeometryInDevicePixels, false);
    if (oldFixedUnit) {
        Q_EMIT fixedGeometryInDevicePixelsChanged();
    }
    if (targetScreenSize() != previousSize) {
        Q_EMIT targetScreenSizeChanged();
    }

    m_layoutId = id;
    m_layoutName = name;
    m_isNewLayout = isNew;
    m_hasUnsavedChanges = isNew;

    Q_EMIT layoutIdChanged();
    Q_EMIT layoutNameChanged();
    Q_EMIT hasUnsavedChangesChanged();

    m_scrollingTemplate->resetState(state, isSystem);

    if (m_undoController) {
        m_undoController->clear();
    }
}

void EditorController::createNewScrollingTemplate()
{
    // Same starting shape the deleted settings-app form seeded: no blueprint
    // columns, width-preset default pointing at the half stop. The vocabulary
    // matches the shipped default list, so a template created here cycles the
    // same stops a screen with no template does — see the KEEP IN SYNC map on
    // ScrollLayoutParams::presetColumnWidths (ScrollTypes.h), which counts this
    // seed among the copies. Spelled out rather than shared because
    // ScrollingTemplate is LGPL and cannot reach the GPL ConfigDefaults.
    PhosphorZones::ScrollingTemplate templ;
    templ.presetColumnWidths = {1.0 / 3.0, 0.5, 2.0 / 3.0, 0.75, 1.0};
    templ.presetWindowHeights = {1.0 / 3.0, 0.5, 2.0 / 3.0, 0.75, 1.0};
    beginTemplateSession(QUuid::createUuid().toString(), PhosphorI18n::tr("New Template"), /*isNew*/ true,
                         EditorTemplateModel::stateFromTemplate(templ), /*isSystem*/ false);
}

void EditorController::loadScrollingTemplate(const QString& templateId)
{
    loadScrollingTemplateInternal(templateId, {});
}

void EditorController::loadScrollingTemplateInternal(const QString& templateId, std::function<void(bool)> onComplete)
{
    const QUuid id = QUuid::fromString(templateId);
    if (id.isNull()) {
        Q_EMIT layoutLoadFailed(PhosphorI18n::tr("That template is no longer available."));
        if (onComplete) {
            onComplete(false);
        }
        return;
    }

    if (m_templateStore) {
        const PhosphorZones::ScrollingTemplate templ = m_templateStore->templateById(id);
        if (templ.isValid()) {
            beginTemplateSession(templ.id.toString(), templ.name, /*isNew*/ false,
                                 EditorTemplateModel::stateFromTemplate(templ), templ.isSystem);
            if (onComplete) {
                onComplete(true);
            }
            return;
        }
    }

    // Absent from the local read view (a template created in another process
    // since our last rescan); ask the placement host asynchronously via
    // layouts.get(templateId).
    const quint64 loadGen = ++m_loadGen;
    ++m_launchCheckGen;
    setLoading(true);
    runWhenIpcSettled([this, loadGen, templateId, onComplete = std::move(onComplete)]() mutable {
        if (loadGen != m_loadGen) {
            return;
        }
        if (!m_ipcClient || !m_ipcClient->isConnected()) {
            setLoading(false);
            qCWarning(lcEditor) << "loadScrollingTemplate: unknown template" << templateId;
            Q_EMIT layoutLoadFailed(PhosphorI18n::tr("That template is no longer available."));
            if (onComplete) {
                onComplete(false);
            }
            return;
        }
        m_ipcClient->call(
            PhosphorPlacementIpc::Target::Layouts, QLatin1StringView("get"), QJsonArray{templateId}, this,
            [this, loadGen, templateId, onComplete = std::move(onComplete)](const PhosphorIpc::IpcReply& reply) {
                if (loadGen != m_loadGen) {
                    return;
                }
                setLoading(false);
                if (!reply.isError() && reply.result.isObject()) {
                    const QJsonObject obj = reply.result.toObject();
                    const QString kind = obj.value(QLatin1String("kind")).toString();
                    if (kind.isEmpty() || kind == PhosphorPlacementIpc::LayoutKind::Template) {
                        PhosphorZones::ScrollingTemplate templ = PhosphorZones::ScrollingTemplate::fromJson(obj);
                        templ.isSystem = obj.value(PhosphorZones::TemplateJsonKeys::IsSystem).toBool();
                        if (templ.isValid()) {
                            beginTemplateSession(templ.id.toString(), templ.name, /*isNew*/ false,
                                                 EditorTemplateModel::stateFromTemplate(templ), templ.isSystem);
                            if (onComplete) {
                                onComplete(true);
                            }
                            return;
                        }
                    }
                }
                qCWarning(lcEditor) << "loadScrollingTemplate: unknown template" << templateId;
                Q_EMIT layoutLoadFailed(PhosphorI18n::tr("That template is no longer available."));
                if (onComplete) {
                    onComplete(false);
                }
            });
    });
}

void EditorController::saveScrollingTemplateNow(quint64 saveGen, quint64 editRevision)
{
    // Clamp the trimmed name before building the payload so BOTH persistence
    // paths (placement IPC and the offline local store) write the same spelling;
    // the host re-applies the identical clamp at its boundary.
    const QString saveName = clampName(m_layoutName.trimmed());
    const QJsonObject payload = m_scrollingTemplate->toWirePayload(m_layoutId, saveName);

    const auto finalizeSaved = [this, saveGen, editRevision, saveName, payload](const QString& savedId) {
        if (saveGen != m_saveGen) {
            return;
        }
        if (m_layoutId != savedId) {
            m_layoutId = savedId;
            Q_EMIT layoutIdChanged();
        }
        m_isNewLayout = false;
        m_scrollingTemplate->clearSystemFlag();
        reloadLocalTemplates();
        const bool editedWhileSaving = (m_editRevision != editRevision);
        if (!editedWhileSaving) {
            if (m_layoutName != saveName) {
                m_layoutName = saveName;
                Q_EMIT layoutNameChanged();
            }
            const bool unsavedCleared = m_hasUnsavedChanges;
            m_hasUnsavedChanges = false;
            PhosphorZones::ScrollingTemplate stored = PhosphorZones::ScrollingTemplate::fromJson(payload);
            m_scrollingTemplate->resetState(EditorTemplateModel::stateFromTemplate(stored), /*isSystem*/ false);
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
        // Additional edits landed while the IPC save was in flight: keep the
        // newer state dirty and skip resetState() / PostSaveAction.
        if (!m_hasUnsavedChanges) {
            m_hasUnsavedChanges = true;
            Q_EMIT hasUnsavedChangesChanged();
        }
        Q_EMIT layoutSaved();
        finishSave(false);
    };

    const auto saveOffline = [this, saveGen, payload, finalizeSaved]() {
        if (saveGen != m_saveGen) {
            return;
        }
        const PhosphorZones::ScrollingTemplate templ = PhosphorZones::ScrollingTemplate::fromJson(payload);
        const QUuid storedId = m_templateStore ? m_templateStore->saveTemplate(templ) : QUuid();
        if (storedId.isNull()) {
            Q_EMIT layoutSaveFailed(PhosphorI18n::tr("Could not save the template. Check that it has a name."));
            finishSave(false);
            return;
        }
        finalizeSaved(storedId.toString());
    };

    if (!m_ipcClient || !m_ipcClient->isConnected()) {
        saveOffline();
        return;
    }

    QJsonObject wirePayload = payload;
    wirePayload.insert(QLatin1String("kind"), QString(PhosphorPlacementIpc::LayoutKind::Template));
    if (m_isNewLayout) {
        wirePayload.remove(QLatin1String("id"));
    }

    const bool wasExisting = !m_isNewLayout;
    const auto sendSave = [this, saveGen, finalizeSaved, saveOffline](const QJsonObject& obj, bool allowRecreate) {
        m_ipcClient->call(
            PhosphorPlacementIpc::Target::Layouts, QLatin1StringView("save"), QJsonArray{obj}, this,
            [this, saveGen, obj, allowRecreate, finalizeSaved, saveOffline](const PhosphorIpc::IpcReply& reply) {
                if (saveGen != m_saveGen) {
                    return;
                }
                if (!reply.isError()) {
                    const QString savedId = reply.result.toObject().value(QLatin1String("id")).toString();
                    if (savedId.isEmpty()) {
                        Q_EMIT layoutSaveFailed(
                            PhosphorI18n::tr("The daemon refused the template. Check that it has a name."));
                        finishSave(false);
                        return;
                    }
                    finalizeSaved(savedId);
                    return;
                }

                // Only unreachable-host transport errors take the offline fallback.
                const bool unreachable = reply.fromClient
                    && (reply.errorCode == QLatin1StringView(PhosphorIpc::ClientErrorCode::NotConnected)
                        || reply.errorCode == QLatin1StringView(PhosphorIpc::ClientErrorCode::ConnectionClosed)
                        || reply.errorCode == QLatin1StringView(PhosphorIpc::ClientErrorCode::Timeout));
                if (unreachable) {
                    saveOffline();
                    return;
                }

                // Saving deliberately recreates a template another process deleted
                // while this editor held it.
                if (allowRecreate && !reply.fromClient
                    && reply.errorCode == QLatin1StringView(PhosphorIpc::ErrorCode::InvalidArg)
                    && reply.errorDetail.value(QLatin1String(PhosphorIpc::ErrorDetail::Path)).toString()
                        == QLatin1String("id")) {
                    QJsonObject recreated = obj;
                    recreated.remove(QLatin1String("id"));
                    m_ipcClient->call(
                        PhosphorPlacementIpc::Target::Layouts, QLatin1StringView("save"), QJsonArray{recreated}, this,
                        [this, saveGen, finalizeSaved, saveOffline](const PhosphorIpc::IpcReply& retryReply) {
                            if (saveGen != m_saveGen) {
                                return;
                            }
                            if (!retryReply.isError()) {
                                const QString savedId =
                                    retryReply.result.toObject().value(QLatin1String("id")).toString();
                                if (!savedId.isEmpty()) {
                                    finalizeSaved(savedId);
                                    return;
                                }
                            }
                            if (retryReply.fromClient
                                && (retryReply.errorCode
                                        == QLatin1StringView(PhosphorIpc::ClientErrorCode::NotConnected)
                                    || retryReply.errorCode
                                        == QLatin1StringView(PhosphorIpc::ClientErrorCode::ConnectionClosed)
                                    || retryReply.errorCode
                                        == QLatin1StringView(PhosphorIpc::ClientErrorCode::Timeout))) {
                                saveOffline();
                                return;
                            }
                            qCWarning(lcEditor) << "saveScrollingTemplate: recreate failed" << retryReply.errorCode
                                                << retryReply.errorMessage;
                            Q_EMIT layoutSaveFailed(PhosphorI18n::tr("Could not save the template."));
                            finishSave(false);
                        });
                    return;
                }

                qCWarning(lcEditor) << "saveScrollingTemplate: daemon error" << reply.errorCode << reply.errorMessage;
                if (!reply.fromClient && reply.errorCode == QLatin1StringView(PhosphorIpc::ErrorCode::InvalidArg)) {
                    Q_EMIT layoutSaveFailed(
                        PhosphorI18n::tr("The daemon refused the template. Check that it has a name."));
                } else {
                    Q_EMIT layoutSaveFailed(PhosphorI18n::tr("Could not save the template."));
                }
                finishSave(false);
            });
    };

    sendSave(wirePayload, wasExisting);
}

} // namespace PlasmaZones
