# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The tests of the layout editor.

include(${PLASMAZONES_TEST_SUPPORT_DIR}/cmake/PlasmaZonesTestSupport.cmake)
plasmazones_test_directory()

# The editor sources that the tests compile.
include_directories(${PROJECT_SOURCE_DIR}/editor/src)

# ═══════════════════════════════════════════════════════════════════════════════
# editor/ - Zone z-order
# ═══════════════════════════════════════════════════════════════════════════════
# zOrder is the zone's index in the list, and EditorWindow.qml stacks zones at
# zoneBaseZ + zOrder while DividerManager derives its own z from the zone count.
# A hole or a tie in the zOrder run therefore mis-paints the canvas and breaks
# divider hit-testing, silently. This pins density across every mutation, plus
# the contract that undoing a delete returns the zone to its original height
# rather than to the top. Beside those, the manager's fixed-zone and input
# edges: a resync of fixed zones is no edit, non-finite input is refused,
# switching custom colors on sets only that property, the geometry snapshot
# the fill and divider undo replay (pixels back verbatim, the relative copy
# re-derived against the current reference, and a cancel's restore left
# unclamped and unmarked), and the clipboard's round trip of a fixed zone.
# Compiles ZoneManager, the undo commands, and the clipboard helper directly
# to keep the test isolated with a minimal link surface.
add_executable(test_zone_zorder test_zone_zorder.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/helpers/ZoneSerialization.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/services/ZoneManager.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/services/ZoneAutoFiller.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/services/zonemanager/divider.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/services/zonemanager/zorder.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/services/zonemanager/serialization.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/undo/commands/BaseZoneCommand.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/undo/commands/DeleteZoneCommand.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/undo/commands/DividerResizeCommand.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/undo/commands/FillZoneCommand.cpp)
# Qt6::Gui is explicit: DeleteZoneCommand derives from QUndoCommand. It arrives
# transitively via plasmazones_core today, but that is not a contract.
target_link_libraries(test_zone_zorder PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_zone_zorder COMMAND test_zone_zorder)

# Scrolling-template edit state: the snapshot/applyState round trip and its
# per-field signal discipline, the wire payload speaking the library's
# ScrollingTemplate schema, undo/redo with gesture-scoped merging and the
# obsolete collapse, and normalizePresetList's floor/sort/dedupe/cap contract.
# Compiles EditorTemplateModel and its undo command directly for isolation,
# without linking EditorController. The test's link stubs cover the two
# member references on the mutation path, and every mutation here goes
# through hand-built commands against a raw QUndoStack. UndoController.cpp
# rides along only because pushCommand references its push(); the stubs keep
# it unreached. Qt6::Gui is explicit for QUndoCommand, same rationale as
# test_zone_zorder above.
add_executable(test_editor_template_model test_editor_template_model.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/EditorTemplateModel.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/undo/UndoController.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/undo/commands/UpdateTemplateCommand.cpp)
target_link_libraries(test_editor_template_model PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
                                                         PhosphorZones::PhosphorZones)
add_test(NAME test_editor_template_model COMMAND test_editor_template_model)

# A desktop renumber moves the allowed desktops that the visibility commands on
# the undo stack restore, the children of a macro too, so an undo after a
# desktop removal restores the same desktops. Compiles UndoController and
# UpdateVisibilityCommand directly for isolation with a minimal link surface.
add_executable(test_editor_visibility_renumber test_editor_visibility_renumber.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/undo/UndoController.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/undo/commands/UpdateVisibilityCommand.cpp)
target_link_libraries(test_editor_visibility_renumber PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
                                                              PhosphorZones::PhosphorZones PhosphorEngine::PhosphorEngine)
add_test(NAME test_editor_visibility_renumber COMMAND test_editor_visibility_renumber)

# The editor's D-Bus client has to read the daemon's ANSWER, not just the reply
# type: updateLayout is declared bool and a refusal comes back as an ordinary
# ReplyMessage, which EditorController::saveLayout then treats as a landed write
# (clean undo stack, no unsaved-changes prompt, work lost on close). The client
# hard-binds the daemon's bus name, so the stub registry has to claim it — the
# shared TEST_LAUNCHER's private bus (see the D-Bus isolation block at the
# bottom) guarantees the name is unowned; when the launcher is unavailable the
# test skips itself if a real daemon already owns the name. Compiles
# DBusLayoutService directly for isolation with a minimal link surface. ILayoutService.h declares its Q_OBJECT base entirely in the header,
# so it is listed explicitly for AUTOMOC.
add_executable(test_dbus_layout_service_replies test_dbus_layout_service_replies.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/services/DBusLayoutService.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/services/ILayoutService.h)
target_link_libraries(test_dbus_layout_service_replies
                      PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
                              PhosphorProtocol::PhosphorProtocol)
add_test(NAME test_dbus_layout_service_replies COMMAND test_dbus_layout_service_replies)

# The layout editor's own read and write of the Editor.* settings: it must read
# config.json exactly as the daemon does (schema defaults, clamps, modifier
# masks) and write only the keys it changed. Compiles EditorOwnedConfig
# directly for isolation with a minimal link surface.
add_executable(test_editor_owned_config test_editor_owned_config.cpp
               ${PROJECT_SOURCE_DIR}/editor/src/helpers/EditorOwnedConfig.cpp)
target_link_libraries(test_editor_owned_config PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_editor_owned_config COMMAND test_editor_owned_config)

# EditorController writes Editor.* settings to config.json without D-Bus
# reloadSettings() calls (both debounced and at shutdown) and live-reloads
# external config.json edits through its filesystem watcher.
add_executable(test_editor_settings_flush test_editor_settings_flush.cpp)
target_link_libraries(test_editor_settings_flush PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::DBus plasmazones_editor_lib
                                                         PhosphorProtocol::PhosphorProtocol)
add_test(NAME test_editor_settings_flush COMMAND test_editor_settings_flush)

# EditorCommandLine flag parsing and EditorLaunchController single-instance
# activation over SingleInstanceSocket (primary acquire, secondary argument and
# XDG activation token forwarding, conflict/malformed handling, retry, and no
# D-Bus registration).
add_executable(test_editor_launch_controller test_editor_launch_controller.cpp)
target_link_libraries(test_editor_launch_controller PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::DBus
                                                            plasmazones_editor_lib)
add_test(NAME test_editor_launch_controller COMMAND test_editor_launch_controller)

# ─── ABOVE THIS LINE: ADD NEW TESTS ───
# The isolation reads the TESTS of this folder, so a test registered below it
# runs on the user's session bus and in the user's XDG folders. The root
# CMakeLists.txt stops the configure when that happens.
phosphor_apply_directory_test_isolation()
plasmazones_finish_test_directory()
