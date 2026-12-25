# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# plasmazones-editor, the layout editor: src/, its QML module in qml/, and its
# desktop entry and AppStream metadata in data/.

include(GenerateExportHeader)

# QTP0004: All QML files are explicitly listed in qt_add_qml_module.
qt_policy(SET QTP0004 NEW)

# ═══════════════════════════════════════════════════════════════════════════════
# Layout Editor
# ═══════════════════════════════════════════════════════════════════════════════

set(plasmazones_editor_lib_SRCS
    src/EditorController.cpp
    src/EditorGapsModel.cpp
    src/EditorGapsModel.h
    src/EditorTemplateModel.cpp
    src/EditorTemplateModel.h
    src/EditorCommandLine.cpp
    src/EditorCommandLine.h
    src/EditorLaunchController.cpp
    src/EditorLaunchController.h
    src/controller/gaps.cpp
    src/controller/layout.cpp
    src/controller/selection.cpp
    src/controller/multiselect.cpp
    src/controller/visibility.cpp
    src/controller/clipboard.cpp
    src/controller/zones.cpp
    src/controller/zoneops.cpp
    src/controller/settings.cpp
    src/controller/scrollingtemplate.cpp
    src/EditorController.h
    src/helpers/BatchOperationScope.h
    src/helpers/EditorOwnedConfig.cpp
    src/helpers/EditorOwnedConfig.h
    src/helpers/ZoneSerialization.cpp
    src/helpers/ZoneSerialization.h
    src/services/EditorIpcClient.cpp
    src/services/EditorIpcClient.h
    src/services/ILayoutService.h
    src/services/IpcLayoutService.cpp
    src/services/IpcLayoutService.h
    src/services/ZoneManager.cpp
    src/services/zonemanager/divider.cpp
    src/services/zonemanager/zorder.cpp
    src/services/zonemanager/serialization.cpp
    src/services/ZoneManager.h
    src/services/ZoneAutoFiller.cpp
    src/services/ZoneAutoFiller.h
    src/services/SnappingService.cpp
    src/services/SnappingService.h
    src/services/TemplateService.cpp
    src/services/TemplateService.h
    src/services/TemplateStrategy.h
    src/undo/UndoController.cpp
    src/undo/UndoController.h
    src/undo/commands/BaseZoneCommand.cpp
    src/undo/commands/BaseZoneCommand.h
    src/undo/commands/CommandId.h
    src/undo/commands/AddZoneCommand.cpp
    src/undo/commands/AddZoneCommand.h
    src/undo/commands/DeleteZoneCommand.cpp
    src/undo/commands/DeleteZoneCommand.h
    src/undo/commands/UpdateZoneGeometryCommand.cpp
    src/undo/commands/UpdateZoneGeometryCommand.h
    src/undo/commands/UpdateZoneNameCommand.cpp
    src/undo/commands/UpdateZoneNameCommand.h
    src/undo/commands/UpdateZoneNumberCommand.cpp
    src/undo/commands/UpdateZoneNumberCommand.h
    src/undo/commands/UpdateZoneAppearanceCommand.cpp
    src/undo/commands/UpdateZoneAppearanceCommand.h
    src/undo/commands/DuplicateZoneCommand.cpp
    src/undo/commands/DuplicateZoneCommand.h
    src/undo/commands/SplitZoneCommand.cpp
    src/undo/commands/SplitZoneCommand.h
    src/undo/commands/FillZoneCommand.cpp
    src/undo/commands/FillZoneCommand.h
    src/undo/commands/DeleteZoneWithFillCommand.cpp
    src/undo/commands/DeleteZoneWithFillCommand.h
    src/undo/commands/DividerResizeCommand.cpp
    src/undo/commands/DividerResizeCommand.h
    src/undo/commands/ChangeZOrderCommand.cpp
    src/undo/commands/ChangeZOrderCommand.h
    src/undo/commands/ApplyTemplateCommand.cpp
    src/undo/commands/ApplyTemplateCommand.h
    src/undo/commands/ClearAllZonesCommand.cpp
    src/undo/commands/ClearAllZonesCommand.h
    src/undo/commands/UpdateLayoutNameCommand.cpp
    src/undo/commands/UpdateLayoutNameCommand.h
    src/undo/commands/ChangeSelectionCommand.cpp
    src/undo/commands/ChangeSelectionCommand.h
    src/undo/commands/BatchUpdateAppearanceCommand.cpp
    src/undo/commands/BatchUpdateAppearanceCommand.h
    src/undo/commands/PasteZonesCommand.cpp
    src/undo/commands/PasteZonesCommand.h
    src/undo/commands/UpdateGapOverrideCommand.cpp
    src/undo/commands/UpdateGapOverrideCommand.h
    src/undo/commands/UpdateFullScreenGeometryCommand.cpp
    src/undo/commands/UpdateFullScreenGeometryCommand.h
    src/undo/commands/UpdateFixedGeometryUnitCommand.cpp
    src/undo/commands/UpdateFixedGeometryUnitCommand.h
    src/undo/commands/ToggleGeometryModeCommand.cpp
    src/undo/commands/ToggleGeometryModeCommand.h
    src/undo/commands/UpdateFixedGeometryCommand.cpp
    src/undo/commands/UpdateFixedGeometryCommand.h
    src/undo/commands/UpdateVisibilityCommand.cpp
    src/undo/commands/UpdateVisibilityCommand.h
    src/undo/commands/UpdateTemplateCommand.cpp
    src/undo/commands/UpdateTemplateCommand.h
)

# Static library of editor controllers, services, and undo commands so the
# executable and editor tests share one compiled copy without duplicating TUs.
add_library(plasmazones_editor_lib STATIC ${plasmazones_editor_lib_SRCS})
target_include_directories(plasmazones_editor_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(plasmazones_editor_lib
    PUBLIC
        plasmazones_core
        PhosphorFsLoader::PhosphorFsLoader
        PhosphorIpc::PhosphorIpcCore  # SingleInstanceSocket and EditorIpcClient
        PhosphorPlacementIpc::PhosphorPlacementIpc  # Placement IPC names and types
        Qt6::Quick
)

# Create the executable first
add_executable(plasmazones-editor src/main.cpp)

# The QML of the editor is in editor/qml/, beside src/ as Afterglow
# keeps afterglow/qml/. Each file keeps the resource path that it had when it
# was in this directory (editor/qml/<file>), so qrc URLs, the qmldir and the
# page registry do not change.
set(_pz_editor_qml ${CMAKE_CURRENT_SOURCE_DIR}/qml)
file(GLOB_RECURSE _pz_editor_qml_files RELATIVE ${_pz_editor_qml} CONFIGURE_DEPENDS ${_pz_editor_qml}/*.qml ${_pz_editor_qml}/*.js)
foreach(_pz_qml_file IN LISTS _pz_editor_qml_files)
    set_source_files_properties(${_pz_editor_qml}/${_pz_qml_file} PROPERTIES QT_RESOURCE_ALIAS editor/qml/${_pz_qml_file})
endforeach()

# ColorUtils.js is imported by relative path from each QML file that uses it, so it needs
# no qmldir entry. NOT about re-evaluation: the file's own `.pragma library` is what makes
# it shared, and it declares one inside Qt's 128-byte scan window. ThemeHelpers.js is
# imported the same way and declares its pragma at the same byte offset, but carries no
# such CMAKE SOURCE PROPERTY, so the two files are inconsistent. The inconsistency stays,
# deliberately and in this direction. The property's whole effect is visible in the
# generated qmldir, which lists ThemeHelpers.js and not ColorUtils.js, and nothing imports
# either through the module URI. Leveling it either way would change what qmllint and
# qmlls read, and no gate in this repo runs them, so there is nothing that would catch a
# regression from the change.
set_source_files_properties(${_pz_editor_qml}/ColorUtils.js PROPERTIES
    QT_QML_SKIP_QMLDIR_ENTRY TRUE
)

# Suppress -Wmissing-include-dirs for the QML module's Qt-managed AUTOMOC
# scratch dirs. KDECompilerSettings enables the warning globally, and
# qt_add_qml_module adds `<target>_autogen/include` to each generated
# sub-target's -I list. The sub-targets without Q_OBJECT (qmltyperegistration,
# resource init) leave it empty, or missing after `--clean-first`, so cc1plus
# warns before AUTOMOC makes it. Directory COMPILE_OPTIONS apply to the targets
# made after this point: the QML module's sub-targets, not plasmazones-editor
# above. settings/CMakeLists.txt does the same.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

# Add QML module to the executable
qt_add_qml_module(plasmazones-editor
    URI org.plasmazones.editor
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES
        ${_pz_editor_qml}/EditorWindow.qml
        ${_pz_editor_qml}/EditorZone.qml
        ${_pz_editor_qml}/TopBar.qml
        ${_pz_editor_qml}/PropertyPanel.qml
        ${_pz_editor_qml}/ControlBar.qml
        ${_pz_editor_qml}/DividerManager.qml
        ${_pz_editor_qml}/DividerHandle.qml
        ${_pz_editor_qml}/ResizeHandles.qml
        ${_pz_editor_qml}/ZoneContent.qml
        ${_pz_editor_qml}/ActionButtons.qml
        ${_pz_editor_qml}/ZoneActionButton.qml
        ${_pz_editor_qml}/ThemeHelpers.js
        ${_pz_editor_qml}/SnapIndicator.qml
        ${_pz_editor_qml}/DimensionTooltip.qml
        ${_pz_editor_qml}/EditorNotifications.qml
        ${_pz_editor_qml}/NotificationBanner.qml
        ${_pz_editor_qml}/ZoneContextMenu.qml
        ${_pz_editor_qml}/EditorShortcuts.qml
        ${_pz_editor_qml}/KeyboardNavigation.qml
        ${_pz_editor_qml}/ZoneDragHandler.qml
        ${_pz_editor_qml}/ZoneFillAnimation.qml
        ${_pz_editor_qml}/ZoneGeometrySync.qml
        ${_pz_editor_qml}/GridOverlay.qml
        ${_pz_editor_qml}/CanvasMouseHandler.qml
        ${_pz_editor_qml}/ZoneOperations.qml
        ${_pz_editor_qml}/HelpDialogContent.qml
        ${_pz_editor_qml}/TemplatePreview.qml
        ${_pz_editor_qml}/TemplateStripCanvas.qml
        ${_pz_editor_qml}/TemplatePropertyPanel.qml
        ${_pz_editor_qml}/PresetChipEditor.qml
        ${_pz_editor_qml}/VisibilitySettingsDialog.qml
        ${_pz_editor_qml}/LayoutSettingsDialog.qml
        ${_pz_editor_qml}/SectionHeader.qml
        # SRP-extracted components from PropertyPanel
        ${_pz_editor_qml}/ColorUtils.js
        ${_pz_editor_qml}/ColorPickerRow.qml
        ${_pz_editor_qml}/OpacitySliderRow.qml
        ${_pz_editor_qml}/AppearanceSpinBox.qml
        ${_pz_editor_qml}/ZoneColorDialog.qml
    )

target_link_libraries(plasmazones-editor
    PRIVATE
        plasmazones_editor_lib
        PhosphorAnimation::PhosphorAnimation  # motion runtime + QML module
        PhosphorAnimationQmlplugin  # Generated by qt_add_qml_module (STATIC)
        # Phosphor.Design: the font of the shell and the bundled font.
        PhosphorDesign::PhosphorDesignQml
        PhosphorDesignQmlplugin  # Generated by qt_add_qml_module (STATIC)
        # Qt6::Widgets is REQUIRED even though editor/src has no direct QWidget
        # usage: the editor runs under QApplication and uses the org.kde.desktop
        # QtQuick Controls style (qqc2-desktop-style), which renders controls
        # through a QtWidgets QStyle. Dropping Widgets here and constructing a
        # QGuiApplication is what crashed third-party styles like Darkly on first
        # paint (discussion #262). The daemon stays QGuiApplication-only — it
        # uses no Kirigami/Controls — so it deliberately does NOT link Widgets.
        Qt6::Widgets
        Qt6::QuickControls2
)

install(TARGETS plasmazones-editor DESTINATION ${KDE_INSTALL_BINDIR})
phosphor_install_embedded(FOR plasmazones-editor)

# Separate precompiled headers for editor library (different PIC/PIE settings than shared lib)
if(ENABLE_PCH)
    target_precompile_headers(plasmazones_editor_lib
        PRIVATE
            <QObject>
            <QString>
            <QList>
            <QVariant>
            <QRect>
            <QDebug>
            <memory>
    )
endif()

# Desktop file for the editor (org.kde naming for portal integration)
install(FILES
    ${PROJECT_SOURCE_DIR}/editor/data/org.phosphor_works.PlasmaZones.Editor.desktop
    DESTINATION ${KDE_INSTALL_APPDIR}
)

# AppStream metainfo: so Discover, GNOME Software and the KDE store list the
# editor with its summary, screenshots and content rating.
install(FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/data/org.phosphor_works.PlasmaZones.Editor.metainfo.xml
    DESTINATION ${KDE_INSTALL_METAINFODIR}
)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
