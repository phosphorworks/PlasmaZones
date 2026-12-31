<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# D-Bus API

This page tells script authors and integrators how PlasmaZones 4.0 replaces `org.phosphor_works.Placement` with local placement IPC and which external D-Bus services remain.

## Retirement of org.phosphor_works.Placement

PlasmaZones 4.0 retires the `org.phosphor_works.Placement` D-Bus service, its 15 interface XML files and its D-Bus activation file.

`plasmazonesd` now exposes placement control, queries and events through `PhosphorPlacementIpc` over local Unix sockets.

| Socket | Path | Purpose |
| --- | --- | --- |
| App socket | `$XDG_RUNTIME_DIR/plasmazones-$WAYLAND_DISPLAY.sock` | Direct connection to `plasmazonesd` (`PLASMAZONES_SOCKET` overrides it) |
| Role socket | `$XDG_RUNTIME_DIR/phosphor-placement-$WAYLAND_DISPLAY.sock` | Host-independent placement socket (`PHOSPHOR_PLACEMENT_SOCKET` overrides it) |

Use `plasmazonesctl` from shell scripts and keybinds. C++ clients link `PhosphorPlacementIpc::PhosphorPlacementIpc` and `PhosphorIpc::PhosphorIpcCore`.

## Command-line client

`plasmazonesctl` talks to the running daemon over the local socket. It prints formatted JSON by default.

```bash
plasmazonesctl list
plasmazonesctl list --all
plasmazonesctl schema placement
plasmazonesctl placement status
plasmazonesctl placement status --field running
plasmazonesctl screens list --compact
plasmazonesctl subscribe placement.windowsChanged --initial --reconnect
```

The [plasmazonesctl reference](plasmazonesctl.md) lists each function and event with its arguments, results and errors.

Pass `--socket PATH` to select a specific socket. Pass `--quiet` to print only errors.

| Exit code | Meaning |
| --- | --- |
| `0` | The command succeeded. |
| `1` | The server returned an error, or the connection closed after the call went out. |
| `2` | The command-line arguments are invalid. |
| `3` | The socket is missing, or the connection failed before the call went out. |
| `4` | The call timed out before an answer arrived. |

While the session is locked, actions except `overlay.hide` and `daemon.quit` fail with `SESSION_LOCKED`. So do `rules.list`, `rules.get`, `settings.runningWindows` and `daemon.report`.

While locked, `placement.windows`, `placement.window` and `settings.get` omit window titles and path settings.

## Migration from org.phosphor_works.Placement

Every interface below belonged to `org.phosphor_works.Placement` in PlasmaZones 3.x. The tables map each interface, method, property and signal to its PlasmaZones 4.0 replacement.

### Control

| 3.x D-Bus member | 4.0 replacement |
| --- | --- |
| `snapWindowToZone(windowId, zone, screen)` | `plasmazonesctl placement moveToZone <windowId> <zone> [screen]` |
| `toggleAutotileForScreen(screen)` | `plasmazonesctl placement toggleTiling [screen]` |
| `getFullState()` | `plasmazonesctl placement status`, `plasmazonesctl placement windows`, `plasmazonesctl layouts list`, `plasmazonesctl assignments states` |
| `generateSupportReport(sinceMinutes)` | `plasmazonesctl daemon report [sinceMinutes]` |
| `quit()` | `plasmazonesctl daemon quit` |
| `getShortcutsJson()` | `plasmazonesctl placement shortcuts` |
| `shortcutsChanged` | `plasmazonesctl subscribe placement.shortcutsChanged` |
| `triggerGestureAction(...)` | Internal compositor bridge (`bridge.call`) |

### LayoutRegistry

| 3.x D-Bus member | 4.0 replacement |
| --- | --- |
| `getLayoutList()`, `getLayoutPreviewList()`, `getScrollingTemplates()` | `plasmazonesctl layouts list [kind]` (`zones`, `template`, `algorithm`) |
| `getLayout(id)`, `getLayoutPreview(id)` | `plasmazonesctl layouts get <id>` |
| `createLayout(...)`, `createLayoutFromJson(...)`, `updateLayout(...)`, `saveScrollingTemplate(...)` | `plasmazonesctl layouts save <json>` |
| `duplicateLayout(id)`, `duplicateScrollingTemplate(id)` | `plasmazonesctl layouts duplicate <id>` |
| `deleteLayout(id)`, `deleteScrollingTemplate(id)` | `plasmazonesctl layouts remove <id>` |
| `importLayout(path)`, `exportLayout(id, path)` | `plasmazonesctl layouts importFile <path>`, `plasmazonesctl layouts exportFile <id> <path>` |
| `setLayoutHidden(...)`, `setLayoutAutoAssign(...)`, `setLayoutAspectRatioClass(...)` | `plasmazonesctl layouts setFlags <id> <flagsJson>` |
| `openEditor*()` | `plasmazonesctl layouts edit [id] [screen] [kind]` |
| `getScreenStates()` | `plasmazonesctl assignments states` |
| `getActiveLayout()`, `getLayoutForScreen*()`, `getAssignedLayoutForScreen()`, `getModeForScreenDesktop()`, `getSnappingLayoutForScreenDesktop()`, `getTilingAlgorithmForScreenDesktop()`, `getScrollingTemplateLayout()` | `plasmazonesctl assignments resolve [screen] [desktop] [activity]` |
| `getAllScreenAssignments()`, `getAllDesktopAssignments()`, `getAllActivityAssignments()`, `getAllCombinedAssignments()`, `getActiveLayoutsForScreens()`, `hasExplicitAssignmentForScreen*()` | `plasmazonesctl assignments list` or `plasmazonesctl assignments states` |
| `setActiveLayout(...)`, `assignLayoutToScreen*()`, `clearAssignment*()`, `setAll*Assignments()`, `setScrollingTemplateLayout(...)`, `setAssignmentEntry(...)`, `applyAssignmentChanges(...)`, `setSaveBatchMode(...)` | `plasmazonesctl assignments apply <changesJson> [sessionOnly]` |
| `chooseMode(...)` | `plasmazonesctl assignments choose <screen> <desktop> <activity> <mode> [layout]` |
| `getQuickLayoutSlot(...)`, `getAllQuickLayoutSlots()` | `plasmazonesctl assignments slots` |
| `setQuickLayoutSlot(...)`, `setAllQuickLayoutSlots(...)` | `plasmazonesctl assignments setSlots <changesJson>` |
| `applyQuickLayout(slot)` | `plasmazonesctl assignments applySlot <mode> <slot> [screen]` |
| `getAvailableScreenIds()` | `plasmazonesctl screens list` |
| `getVirtualDesktopCount()`, `getVirtualDesktopNames()`, `getVirtualDesktopIds()`, `getCurrentVirtualDesktop()` | `plasmazonesctl desktops list` |
| `isActivitiesAvailable()`, `getActivities()`, `getCurrentActivity()`, `getActivityInfo()`, `getAllActivitiesInfo()` | `plasmazonesctl desktops activities` |
| `layoutChanged`, `layoutPropertyChanged`, `layoutListChanged`, `scrollingTemplatesChanged`, `layoutCreated`, `layoutDeleted` | `plasmazonesctl subscribe layouts.changed` |
| `activeLayoutChanged`, `activeLayoutIdChanged`, `screenLayoutChanged`, `activeLayoutForScreenChanged`, `screenStatesChanged`, `assignmentChangesApplied` | `plasmazonesctl subscribe assignments.changed` |
| `quickLayoutSlotsChanged` | `plasmazonesctl subscribe assignments.slotsChanged` |
| `virtualDesktopCountChanged`, `virtualDesktopIdsChanged`, `virtualDesktopNamesChanged` | `plasmazonesctl subscribe desktops.changed` |
| `currentActivityChanged`, `activitiesChanged` | `plasmazonesctl subscribe desktops.activitiesChanged` |
| `daemonReady` | Socket readiness and `plasmazonesctl placement status` (internal `bridge.signal` for the KWin effect) |

### Screen

| 3.x D-Bus member | 4.0 replacement |
| --- | --- |
| `getScreens()`, `getPhysicalScreens()` | `plasmazonesctl screens list` |
| `getScreenInfo(screen)`, `getScreenId(...)`, `getPrimaryScreen()`, `getAvailableGeometry(screen)`, `getScreenGeometry(screen)`, `getVirtualScreenConfig(screen)`, `getEffectiveScreenAt(...)` | `plasmazonesctl screens get <screen>` (pass `""` for the focused screen) or `plasmazonesctl screens list` |
| `setVirtualScreenConfig(screen, config)` | `plasmazonesctl screens setVirtual <screen> <partsJson>` |
| `screenAdded`, `screenRemoved`, `screenGeometryChanged`, `virtualScreensChanged`, `availableGeometryChanged` | `plasmazonesctl subscribe screens.changed` |
| `setPrimaryScreenFromKWin(...)`, `setAvailableGeometryFromKWin(...)`, `setPixelSizeFromKWin(...)`, `swapVirtualScreenInDirection(...)`, `rotateVirtualScreens(...)` | Internal compositor bridge (`bridge.call`) and shortcut actions |

### Snap, Tiling and Autotile

| 3.x D-Bus member | 4.0 replacement |
| --- | --- |
| `Tiling.enabled`, `Tiling.managedScreens`, `Tiling.activeLayouts` | `plasmazonesctl placement status` and `plasmazonesctl assignments states` |
| `Tiling.currentTilesJson(screen)` | `plasmazonesctl placement tiles [screen]` |
| `Tiling.managedFocusedWindow()` | `plasmazonesctl placement status --field focusedWindow` |
| `Tiling.retile(screen)` | `plasmazonesctl placement retile [screen]` (omitting `screen` retiles only the focused screen) |
| `Tiling.retileAllScreens()` | Call `plasmazonesctl placement retile <screen>` for each screen in `managedScreens` from `plasmazonesctl placement status` |
| `Snap.snapAllWindows(screen)` | `plasmazonesctl placement snapAll [screen]` |
| `Snap.resnapCurrentAssignments()` | `plasmazonesctl placement resnap [screen]` |
| `Snap.moveWindowToZone(windowId, zone)`, `Snap.snapToZoneByNumber(zone, screen)` | `plasmazonesctl placement moveToZone <windowId> <zone> [screen]` |
| `Snap.swapWindowsById(...)`, `Autotile.swapWindows(a, b)` | `plasmazonesctl placement swap <windowId> <otherWindowId>` |
| `Autotile.promoteToMaster(windowId)` | `plasmazonesctl placement promote <windowId>` |
| `Snap.restoreWindowSize()` | `plasmazonesctl placement restoreSize` |
| `Snap.focusAdjacentZone(direction)`, `Autotile.focusNext()`, `Autotile.focusPrevious()` | `plasmazonesctl placement focusDirection <direction> [screen]` (`left`, `right`, `up`, `down`, `next`, `previous`) |
| `Autotile.focusMaster()` | Query `plasmazonesctl placement tiles [screen]` and call `plasmazonesctl placement activate <windowId>` on the first non-floating tile |
| `Snap.toggleFloatForWindow(windowId, screen)` | `plasmazonesctl placement toggleFloating <windowId>` |
| `Snap.setWindowFloat(windowId, floating)` | `plasmazonesctl placement setFloating <windowId> <floating>` |
| `Autotile.toggleMaximizeToEdges(windowId)` | No public `plasmazonesctl` command (use the keyboard shortcut or internal compositor bridge). `strip toggleMaximizeToEdges` applies to scrolling screens only. |
| `Autotile.availableAlgorithms()`, `Autotile.algorithmInfo(id)` | `plasmazonesctl layouts list algorithm` and `plasmazonesctl layouts get <id>` |
| `Autotile.algorithm`, `Autotile.masterRatio`, `Autotile.masterCount`, `Autotile.smartGaps`, `Autotile.focusNewWindows`, `Autotile.increaseMaster*()`, `Autotile.decreaseMaster*()` | `plasmazonesctl settings get`, `plasmazonesctl settings set`, `plasmazonesctl assignments apply` |
| `Autotile.innerGap`, `Autotile.outerGap` | `plasmazonesctl rules list` and `plasmazonesctl rules save` (rule-backed) or `plasmazonesctl settings get` |
| `Tiling.tilingChanged`, `Tiling.enabledChanged`, `Tiling.managedScreensChanged`, `Tiling.activeLayoutsChanged`, `Autotile.algorithmChanged`, `Autotile.configChanged` | `plasmazonesctl subscribe placement.statusChanged`, `plasmazonesctl subscribe placement.tilesChanged`, `plasmazonesctl subscribe assignments.changed` |
| `Tiling.focusedWindowChanged` | `plasmazonesctl subscribe placement.focusChanged` |
| `Tiling.windowFloatingChanged`, `Tiling.windowsUntiledOnScreen` | `plasmazonesctl subscribe placement.windowsChanged` |
| Compositor lifecycle methods and signals (`windowOpened`, `windowClosed`, `windowsTileRequested`, `windowSnapped`, `resnapToNewLayout`, `scrollTabStrips`, etc.) | Internal compositor bridge (`bridge.call` and `bridge.signal`) |

### Scrolling

| 3.x D-Bus member | 4.0 replacement |
| --- | --- |
| `scrollingScreens` | `plasmazonesctl placement status` |
| `stripModelJson(screen)`, `visibleStripJson(screen)`, `presetVocabularyJson(screen)`, `blueprintProgressJson(screen)`, `scrollColumnGroups(screen)` | `plasmazonesctl strip get [screen]` |
| `focusColumn(delta, screen)` | `plasmazonesctl strip focusStep <delta> [screen]` |
| `focusColumnAt(column, screen)` | `plasmazonesctl strip focus <column> [screen]` |
| `moveColumnTo(from, to, screen)` | `plasmazonesctl strip moveColumn <from> <to> [screen]` |
| `moveWindowToColumnAsTab(windowId, column)` | `plasmazonesctl strip moveToTab <windowId> <column>` |
| `scrollView(delta, screen)` | `plasmazonesctl strip scroll <delta> [screen]` |
| `scrollViewByPx(pixels, screen)` | `plasmazonesctl strip scrollPixels <pixels> [screen]` |
| `toggleMaximizeColumn(windowId)` | `plasmazonesctl strip toggleMaximizeColumn <windowId>` |
| `toggleMaximizeToEdges(windowId)` | `plasmazonesctl strip toggleMaximizeToEdges <windowId>` |
| `linkColumn(windowId, delta)`, `unlinkColumn(windowId)` | `plasmazonesctl strip link <windowId> <delta>`, `plasmazonesctl strip unlink <windowId>` |
| `stripChanged`, `stripContextChanged`, `scrollColumnGroupsChanged`, `scrollingScreensChanged` | `plasmazonesctl subscribe strip.changed` |
| Compositor strip methods (`commitScrollPan`, `setColumnWidth*`, `setWindowHeight*`, `clearWindowedFullscreen`, `reapplyWindowGeometry`, `reportCommittedSize`, `setWindowFullscreenFloat`, `centeredResizeSpan`, `scrollEffectBehaviour`, `stripEpochs`, `scrollFocusScrollBlockedWindows`) | Internal compositor bridge (`bridge.call`) and `plasmazonesctl placement resizeStep` |

### WindowTracking, WindowDrag, Overlay and ZoneDetection

| 3.x D-Bus member | 4.0 replacement |
| --- | --- |
| `WindowTracking.getAllWindowStates()`, `getWindowStatesForDesktop()`, `getSnappedWindows()`, `getFloatingWindows()`, `getUrgentWindows()`, `findWindowByPid()` | `plasmazonesctl placement windows [filterJson]` |
| `WindowTracking.getWindowState(id)`, `getWindowMetadata(id)`, `getZoneForWindow(id)`, `isWindowFloating(id)` | `plasmazonesctl placement window <windowId>` |
| `WindowTracking.activateWindow(id)` | `plasmazonesctl placement activate <windowId>` |
| `WindowTracking.moveWindowToDesktop(id, desktop)` | `plasmazonesctl placement moveToDesktop <windowId> <desktop>` |
| `WindowTracking.setWindowFloating(id, floating)`, `setWindowFloatingForScreen(...)` | `plasmazonesctl placement setFloating <windowId> <floating>` |
| `WindowTracking.windowStateChanged`, `windowZoneChanged`, `windowFloatingChanged`, `windowMetadataChanged`, `windowUrgencyChanged` | `plasmazonesctl subscribe placement.windowsChanged` |
| `WindowDrag.registerDropProxy(screen, json)`, `unregisterDropProxy(screen)` | `plasmazonesctl placement setDropProxy <screen> <proxyJson>`, `plasmazonesctl placement clearDropProxy <screen>` |
| `Overlay.showOverlay(screen)`, `hideOverlay()` | `plasmazonesctl overlay show [screen]`, `plasmazonesctl overlay hide` |
| `Overlay.highlightZone(id)`, `highlightZones(ids)`, `clearHighlight()` | `plasmazonesctl overlay highlight <zoneIdsJson>` (empty list clears) |
| `ZoneDetection.getZonesForScreen(screen)`, `getAllZoneGeometries(screen)`, `getZoneGeometry(...)`, `WindowTracking.getEmptyZones(screen)`, `getWindowsInZone(...)` | `plasmazonesctl placement zones [screen]` |
| Compositor drag, snap-assist, thumbnail and tracking calls (`beginDrag`, `updateDragCursor`, `endDrag`, `setWindowThumbnailDmabuf`, `setSnapAssistThumbnail`, `setWindowMetadata`, `setFrameGeometry`, `detectZone*`, etc.) | Internal compositor bridge (`bridge.call` and `bridge.signal`) |

### Rules

| 3.x D-Bus member | 4.0 replacement |
| --- | --- |
| `getAllRules()` | `plasmazonesctl rules list` |
| `addRule(json)`, `updateRule(id, json)` | `plasmazonesctl rules save <ruleJson>` |
| `setRuleEnabled(id, enabled)` | `plasmazonesctl rules setEnabled <id> <enabled>` |
| `removeRule(id)` | `plasmazonesctl rules remove <id>` |
| `windowRulesHeldOnRenumber()` | `plasmazonesctl rules status` |
| `setAllRules(...)`, `setRulePriority(...)`, `resetManagedDefaults()`, `reloadRules()` | Edit `~/.config/phosphor-works/plasmazones/rules.json` (the daemon watches the file) or save rules with `plasmazonesctl rules save` |
| `rulesChanged` | `plasmazonesctl subscribe rules.changed` |

### Settings

| 3.x D-Bus member | 4.0 replacement |
| --- | --- |
| `getAllSettings()`, `getSetting(key)`, `getSettings(keys)` | `plasmazonesctl settings get [keysJson]` |
| `getSettingKeys()`, `getSettingSchema(key)`, `getAllSettingSchemas()` | `plasmazonesctl settings schema [keysJson]` |
| `setSetting(key, value)`, `setSettings(map)` | `plasmazonesctl settings set <valuesJson>` |
| Live preview without writing to disk | `plasmazonesctl settings preview <valuesJson>` and `plasmazonesctl settings endPreview` |
| `requestRunningWindows()`, `runningWindowsAvailable` | `plasmazonesctl settings runningWindows` |
| `reloadSettings()`, `saveSettings()`, `resetToDefaults()`, `getPerScreenSettings()`, `setPerScreenSetting*()`, `clearPerScreenSettings()` | Edit `~/.config/phosphor-works/plasmazones/config.json` (watched automatically) or use `plasmazonesctl settings set` |
| `settingsChanged`, `editorSettingsChanged`, `motionProfileTreeChanged` | `plasmazonesctl subscribe settings.changed` and `plasmazonesctl subscribe settings.applied` |
| `sessionIdleChanged`, `provideRunningWindows` | Internal compositor bridge (`bridge.call` and `bridge.signal`) |

Keep the `_version` line when you edit `config.json`. For a new file, change one setting with
`plasmazonesctl settings set`, so that PlasmaZones writes the file with the line. When the line is missing and the file
has a name that this version does not know, PlasmaZones converts the file from version 1. Some settings are then lost.

### Shader and CompositorBridge

| 3.x D-Bus member | 4.0 replacement |
| --- | --- |
| `Shader.*` (`availableShaders`, `shaderInfo`, `defaultShaderParams`, `translateShaderParams`, `refreshShaders`, `shadersChanged`, etc.) | Reads shader packs directly from `$XDG_DATA_DIRS/phosphor-works/shaders/` and `~/.local/share/phosphor-works/shaders/` with filesystem watching (`PhosphorShaders` and `PhosphorSurface`) |
| `CompositorBridge.registerBridge(...)`, `reportModifierState(...)`, `bridgeRegistered`, `modifierStateChanged` | Internal compositor bridge (`bridge.open` and `bridge.call`) |

## External D-Bus services

PlasmaZones still uses D-Bus to integrate with KDE Plasma, KWin, systemd, logind and desktop portals. These interfaces belong to the desktop and the operating system.

| D-Bus service | Bus | Use in PlasmaZones |
| --- | --- | --- |
| `org.kde.KWin` | Session | Detects a KWin session, reads KWin version, tracks virtual desktops via the `org.kde.KWin.VirtualDesktopManager` interface on `/VirtualDesktopManager` and runs KWin scripting and reconfiguration hooks |
| `org.kde.ActivityManager` | Session | Tracks Plasma activities and current activity |
| `org.kde.plasmashell` | Session | Queries Plasma panel geometry and struts |
| `org.kde.kglobalaccel` | Session | Registers global keyboard shortcuts through `PhosphorShortcuts` |
| `org.freedesktop.portal.Desktop` | Session | Registers global shortcuts and portal integration where KGlobalAccel is absent |
| `org.freedesktop.systemd1` | Session | Tracks `plasma-workspace.target` readiness and session start time |
| `org.freedesktop.login1` | System | Subscribes to `PrepareForSleep` and lock state changes |
| `org.freedesktop.Notifications` | Session | Displays desktop notifications when Vulkan or the KWin effect is unavailable |
| `org.freedesktop.ScreenSaver` | Session | Monitors screen lock state to gate placement IPC actions while locked |

## See also

- [Use](USAGE.md)
- [Troubleshooting](TROUBLESHOOTING.md)
- [Development reference](DEVELOPMENT.md)
