# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Translations (Qt Linguist)
#
# Daemon, KCM and control module use Qt Linguist (.ts/.qm). lupdate scans source
# files directly - i18n()/i18nc() are backed by Q_DECLARE_TR_FUNCTIONS(plasmazones)
# in phosphor_i18n.h, so lupdate recognizes them as tr() calls.
#
#   make update-ts   - run lupdate to refresh .ts from source
#   make (default)   - compiles translations/*.ts → .qm
#
# Included from the top-level CMakeLists.txt via include(), so it runs in
# that scope (every variable set here stays visible to the caller, exactly
# as if the block were still inline).
find_package(Qt6LinguistTools QUIET)

# Source files for lupdate string extraction.
#
# The daemon and KCM load the same plasmazones catalog at runtime via
# PlasmaZones::loadTranslations(), so they share one translation context and
# one source set. The `plasmazones` control module plugin keeps its own catalog
# (control-module-plasmazones_<lang>.ts), which settings/CMakeLists.txt adds to
# update-ts. The settings module sources are therefore not in the set below.
# That set is the whole app tree, not a per-binary list: partitioning it by
# binary is what produced every extraction gap this file has had.
# plasmazones/src/daemon/lifecycle.cpp lost a user-facing notification when the
# daemon.cpp split moved it out of a listed file, and
# libs/plasmazones-core/src/config/settingsvaluelabels.cpp was unreachable until
# someone happened to notice. Headers are included because PhosphorI18n::tr()
# calls live in them too.
#
# "Whole app tree" means src/, kcm/ and kwin-effect/. libs/ is NOT swept
# wholesale: those are LGPL components with their own consumers, and most of
# them ship untranslated by design. If another library starts carrying
# user-facing text, it has to be added deliberately, and this comment is the
# reason it will not happen by accident.
#
# CONFIGURE_DEPENDS makes the build re-run the glob, so a newly-added file is
# extractable without a manual `cmake` invocation.
file(GLOB_RECURSE PLASMAZONES_I18N_SOURCES CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/plasmazones/src/*.cpp"
    "${PROJECT_SOURCE_DIR}/plasmazones/src/*.h"
    "${PROJECT_SOURCE_DIR}/libs/*.cpp"
    "${PROJECT_SOURCE_DIR}/libs/*.h"
    "${PROJECT_SOURCE_DIR}/kcm/*.cpp"
    "${PROJECT_SOURCE_DIR}/kcm/*.h"
    # The KWin effect carries user-facing text of its own since the scrolling
    # tab indicators moved into it (the untitled-tab placeholder); it loads
    # the same "plasmazones" catalog at construction.
    "${PROJECT_SOURCE_DIR}/kwin-effect/*.cpp"
    "${PROJECT_SOURCE_DIR}/kwin-effect/*.h"
)
# The messages about a mistake in a settings file, which the daemon shows. The libraries that write them have no
# catalog of their own.
file(GLOB _settings_message_sources CONFIGURE_DEPENDS
    "${phosphor-libs_SOURCE_DIR}/libs/phosphor-fsloader/src/settingsfile.cpp"
    "${phosphor-libs_SOURCE_DIR}/libs/phosphor-rules/src/*.cpp"
)
list(APPEND PLASMAZONES_I18N_SOURCES ${_settings_message_sources})
# The engine runtime is NOT in PlasmaZones' catalog. Its C++ translates under
# its own context (RuntimeI18n, <PhosphorEngineRuntime/RuntimeI18n.h>), and its overlay
# QML (the library's qml/, loaded only by the runtime's overlay engine) through qsTr(), each
# file's name its context, into its own catalog,
# phosphor-engine-runtime_<lang>.ts, which goes with it into phosphor-engine-libs.
# lupdate reads qsTr() natively, so the overlay QML needs no stub step.
# The engine runtime's sources are all phosphor-engine-libs' (libs/phosphor-engine-runtime);
# everything still in plasmazones/src is PlasmaZones' own and translates in its
# catalog.
file(GLOB_RECURSE PHOSPHOR_ENGINE_RUNTIME_I18N_SOURCES CONFIGURE_DEPENDS
    "${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-engine-runtime/src/*.cpp"
    "${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-engine-runtime/include/*.h"
    "${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-engine-runtime/qml/*.qml"
)
# QML files that call i18n() in the shared plasmazones catalog. Currently none
# exist after the layout editor moved to standalone Mullion. settings/ extracts
# its own QML through settings/CMakeLists.txt. Keep the list explicit so future
# QML files can be added here and empty lists skip stub extraction cleanly.
set(PLASMAZONES_I18N_QML "")

# QML that calls qsTr() goes to lupdate raw, because lupdate reads qsTr()
# natively. qsTr keeps the enclosing component as the message context instead
# of "plasmazones"; that is fine, because a .qm holds every context and
# QTranslator resolves per context at lookup time.
#
# Deliberately NOT extended to libs/phosphor-shell-*: those surfaces follow the
# shell subtree's own convention of shipping untranslated, and pulling them in
# would add contexts nobody translates.
#
# kcm/ is here rather than in the stub glob above for a reason: the
# About KCM is a plugin inside systemsettings, which installs no
# PhosphorLocalizedContext, so i18n() there had no backing at all and its nine
# extracted messages could never be served. Its QML calls qsTr() and the plugin
# installs a plain QTranslator itself (kcm/about/kcmabout.cpp), which needs no
# link against plasmazones_core.
file(GLOB_RECURSE PLASMAZONES_I18N_QML_QSTR CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/kcm/*.qml"
)

# QML is NOT handed to lupdate directly. lupdate's QML parser only recognizes
# qsTr()/qsTranslate(), and our QML calls i18n()/i18nc()/i18np()/i18ncp() via
# PhosphorLocalizedContext, so lupdate read every .qml and extracted nothing:
# the whole QML UI was untranslatable for as long as this file has existed.
# tools/qml-i18n-stubs.py transcribes each call into a C++ stub that lupdate
# does understand, and those stubs go to lupdate instead. See that script for
# why -tr-function-alias cannot express the shape we need.
#
# KNOWN CAVEAT: the committed catalogs' <location> entries for QML strings
# point into this gitignored stub tree, so on a fresh clone a translator has
# no on-disk source context for them until update-ts regenerates the stubs.
# The stub filenames mirror the real .qml paths (translations/.qml-stubs/
# src/.../Foo.qml.cpp, same line numbers), so the mapping back to the real
# source is mechanical.
set(_qml_stub_dir "${PROJECT_SOURCE_DIR}/plasmazones/data/translations/.qml-stubs")

# Collect all .ts files once (en template + per-language); the compile list
# below filters the template back out.
file(GLOB _all_ts_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/plasmazones/data/translations/plasmazones_*.ts")

# Per-language .ts files (plasmazones_de.ts, plasmazones_fr.ts, etc.)
# Flat layout: translations/plasmazones_<lang>.ts → plasmazones_<lang>.qm
# The English source template is excluded from compilation (no translations).
set(TRANSLATION_TS_FILES ${_all_ts_files})
list(FILTER TRANSLATION_TS_FILES EXCLUDE REGEX "plasmazones_en\\.ts$")

# The engine runtime's catalog, same layout: phosphor-engine-runtime_<lang>.ts.
# Unlike PlasmaZones' catalog the English one is compiled too: it holds the
# English plural forms of the overlay's qsTr() calls that pass a count, which
# the source text alone cannot give.
file(GLOB _runtime_ts_files CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/plasmazones/data/translations/phosphor-engine-runtime_*.ts")
set(RUNTIME_TRANSLATION_TS_FILES ${_runtime_ts_files})

# --- update-ts target ---
# PhosphorI18n::tr() uses Q_DECLARE_TR_FUNCTIONS(plasmazones), so lupdate
# recognizes the C++ side natively. QML goes through the stub step first.
#
# lupdate never writes the committed catalogs directly. It writes work copies
# in ${PHOSPHOR_TS_WORK_DIR}, and tools/ts-update.py merges only the real
# message changes back (added and removed messages, changed comments). The
# locations of the sources outside this tree (the pinned libraries, the build
# directory) depend on the machine, so a direct run rewrote thousands of
# locations and hid the change. See that tool for the merge rules.
find_package(Python3 COMPONENTS Interpreter QUIET)
set(PHOSPHOR_TS_WORK_DIR "${CMAKE_BINARY_DIR}/ts-work")
set(PHOSPHOR_TS_UPDATE_TOOL "${PROJECT_SOURCE_DIR}/tools/ts-update.py")
# phosphor_ts_work_files(OUT_VAR CATALOG...): the work copy of each catalog.
function(phosphor_ts_work_files out_var)
    set(_work "")
    foreach(_ts IN LISTS ARGN)
        get_filename_component(_name "${_ts}" NAME)
        list(APPEND _work "${PHOSPHOR_TS_WORK_DIR}/${_name}")
    endforeach()
    set(${out_var} ${_work} PARENT_SCOPE)
endfunction()
# The arguments of `ts-update.py merge` that name the trees outside this one.
set(PHOSPHOR_TS_MERGE_ARGS
    --work-dir ${PHOSPHOR_TS_WORK_DIR}
    --source-dir ${PROJECT_SOURCE_DIR}
    --build-dir ${CMAKE_BINARY_DIR}
    --root "phosphor-engine-libs=${phosphor-engine-libs_SOURCE_DIR}"
    --root "phosphor-libs=${phosphor-libs_SOURCE_DIR}")
phosphor_ts_work_files(_all_ts_work ${_all_ts_files})
# Every catalog, the ones of the settings app included: the merge runs once over
# all of them, so a string that moved from one catalog to another keeps its
# translation (update-ts-settings, a dependency, prepares and extracts those).
file(GLOB _every_ts_file CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/plasmazones/data/translations/*.ts")
phosphor_ts_work_files(_runtime_ts_work ${_runtime_ts_files})
if(Qt6LinguistTools_FOUND AND Python3_Interpreter_FOUND)
    # The stub list is only known after the script runs, so lupdate is pointed
    # at the whole stub tree via the @list file the script writes. Skip the
    # stub step and @list argument cleanly when PLASMAZONES_I18N_QML is empty.
    set(_qml_stub_commands)
    set(_qml_stub_lupdate_arg)
    if(PLASMAZONES_I18N_QML)
        set(_qml_stub_commands
            COMMAND ${CMAKE_COMMAND} -E rm -rf ${_qml_stub_dir}
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/qml-i18n-stubs.py
                --source-root ${PROJECT_SOURCE_DIR}
                --out-dir ${_qml_stub_dir}
                --list ${_qml_stub_dir}/stubs.txt
                ${PLASMAZONES_I18N_QML}
        )
        set(_qml_stub_lupdate_arg "@${_qml_stub_dir}/stubs.txt")
    endif()
    add_custom_target(update-ts
        COMMENT "Updating .ts translation files from source (lupdate)"
        ${_qml_stub_commands}
        COMMAND ${Python3_EXECUTABLE} ${PHOSPHOR_TS_UPDATE_TOOL} prepare --work-dir ${PHOSPHOR_TS_WORK_DIR}
            ${_all_ts_files} ${_runtime_ts_files}
        # -no-obsolete: drop `type="vanished"` / `type="obsolete"` entries for
        # sources that no longer exist. Without it every rename leaves its old
        # string behind in all seven catalogs forever, and a routine refresh
        # produces dozens of dead <message> blocks that bury the real diff. The
        # committed catalogs already carry none, so this makes the target
        # reproduce the state the repo is actually kept in rather than relying
        # on whoever runs it remembering the flag.
        #
        # The trade-off is deliberate: if a scrape gap (see the incident notes
        # in this file's history) makes lupdate miss a still-live string, this
        # flag deletes its translations from all seven catalogs in the same
        # run. That deletion is NOT data loss — the catalogs are committed, so
        # `git diff` shows every dropped <message> before it is ever pushed,
        # and the translations come back verbatim from git history once the
        # scrape gap is fixed. Review the catalog diff after every update-ts
        # run; a wave of deletions you did not expect IS the scrape-gap alarm.
        COMMAND Qt6::lupdate
            -no-obsolete
            -I ${PROJECT_SOURCE_DIR}/plasmazones/src
            -I ${PROJECT_SOURCE_DIR}/libs/plasmazones-core/src
            ${PLASMAZONES_I18N_SOURCES}
            ${PLASMAZONES_I18N_QML_QSTR}
            ${_qml_stub_lupdate_arg}
            -ts ${_all_ts_work}
        # The engine runtime's catalog, from its own sources only. Its include
        # directory is on the path so lupdate reads the
        # Q_DECLARE_TR_FUNCTIONS(PhosphorEngineRuntime) of RuntimeI18n.h.
        # Without it lupdate files every RuntimeI18n::tr() string under a
        # "RuntimeI18n" context that the runtime never looks up.
        COMMAND Qt6::lupdate
            -no-obsolete
            -I ${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-engine-runtime/include
            -I ${PROJECT_SOURCE_DIR}/plasmazones/src
            -I ${PROJECT_SOURCE_DIR}/libs/plasmazones-core/src
            ${PHOSPHOR_ENGINE_RUNTIME_I18N_SOURCES}
            -ts ${_runtime_ts_work}
        COMMAND ${Python3_EXECUTABLE} ${PHOSPHOR_TS_UPDATE_TOOL} merge ${PHOSPHOR_TS_MERGE_ARGS}
            ${_every_ts_file}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        VERBATIM
    )
elseif(Qt6LinguistTools_FOUND)
    add_custom_target(update-ts
        COMMAND ${CMAKE_COMMAND} -E echo "Python3 not found; needed to extract i18n() from QML"
    )
else()
    add_custom_target(update-ts
        COMMAND ${CMAKE_COMMAND} -E echo "Qt6LinguistTools not found; install qt6-tools-dev"
    )
endif()

# --- Compile .ts → .qm and install ---
# Output: plasmazones_de.qm, plasmazones_fr.qm, etc.
# QTranslator::load(locale, "plasmazones", "_", dir) finds these by name.
if(Qt6LinguistTools_FOUND AND TRANSLATION_TS_FILES)
    # LRELEASE_TARGET, not a bare positional name. qt_add_lrelease's legacy
    # one-target signature only engages `if(TARGET "${legacy_target}")`, and
    # nothing here declares a plasmazones_translations target beforehand, so a
    # positional argument was parsed, found not to be a target, reset to ""
    # and silently discarded. The driving target then fell back to Qt's
    # default ${PROJECT_NAME}_lrelease, i.e. PlasmaZones_lrelease, and
    # `cmake --build build --target plasmazones_translations` failed with "no
    # rule to make target". Naming it explicitly also lets the plasmazones
    # tier attach to a name we own rather than to Qt's internal one.
    qt_add_lrelease(
        LRELEASE_TARGET plasmazones_translations
        TS_FILES ${TRANSLATION_TS_FILES}
        QM_FILES_OUTPUT_VARIABLE QM_FILES
    )
    install(FILES ${QM_FILES} DESTINATION ${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/${PLASMAZONES_APP_DIRECTORY_NAME}/translations)
endif()

# The catalog of the plasmazones control module: control-module-plasmazones_<lang>.qm,
# loaded by PlasmaZonesModule::prepare() when Facet loads the plugin. The English
# file is the source template.
file(GLOB CONTROL_MODULE_TRANSLATION_TS_FILES CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/plasmazones/data/translations/control-module-plasmazones_*.ts")
list(FILTER CONTROL_MODULE_TRANSLATION_TS_FILES EXCLUDE REGEX "_en\\.ts$")
if(Qt6LinguistTools_FOUND AND CONTROL_MODULE_TRANSLATION_TS_FILES)
    qt_add_lrelease(
        LRELEASE_TARGET plasmazones_control_module_translations
        TS_FILES ${CONTROL_MODULE_TRANSLATION_TS_FILES}
        QM_FILES_OUTPUT_VARIABLE CONTROL_MODULE_QM_FILES
    )
    install(FILES ${CONTROL_MODULE_QM_FILES} DESTINATION ${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/${PLASMAZONES_APP_DIRECTORY_NAME}/translations)
endif()

# The engine runtime's catalog: phosphor-engine-runtime_<lang>.qm, which
# loadRuntimeTranslations() (<PhosphorEngineRuntime/RuntimeI18n.h>) finds by name.
if(Qt6LinguistTools_FOUND AND RUNTIME_TRANSLATION_TS_FILES)
    qt_add_lrelease(
        LRELEASE_TARGET phosphor_engine_runtime_translations
        TS_FILES ${RUNTIME_TRANSLATION_TS_FILES}
        QM_FILES_OUTPUT_VARIABLE RUNTIME_QM_FILES
    )
    install(FILES ${RUNTIME_QM_FILES} DESTINATION ${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/translations)
endif()

# The catalogs of the shared controls: phosphor-design_<lang>.qm. phosphor-design
# does not install them into an app that embeds it. The packages leave them out,
# because Facet owns them.
if(TARGET phosphor_design_translations)
    get_property(_design_qm_files GLOBAL PROPERTY PHOSPHOR_DESIGN_QM_FILES)
    install(FILES ${_design_qm_files} DESTINATION ${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/translations)
endif()
