# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# plasmazonesd, the PlasmaZones daemon: its sources in src/ link
# PhosphorPlacementDBus from phosphor-engine-libs. This directory also holds
# the installed data in data/ and the test suite in tests/, which the root
# CMakeLists.txt adds after every program.
# The data here also holds what the whole app shares: the translation catalogs,
# the What's New list and the placement host descriptor.

add_subdirectory(src)

# Install D-Bus interface XMLs (one per interface). Keep in sync with
# data/dbus/*.xml on disk, third-party clients (and qdbus-qt6 introspection)
# resolve interfaces against these files post-install.
install(FILES
    data/dbus/org.phosphor_works.Placement.Autotile.xml
    data/dbus/org.phosphor_works.Placement.CompositorBridge.xml
    data/dbus/org.phosphor_works.Placement.Control.xml
    data/dbus/org.phosphor_works.PlasmaZones.Editor.xml
    data/dbus/org.phosphor_works.Placement.LayoutRegistry.xml
    data/dbus/org.phosphor_works.Placement.Overlay.xml
    data/dbus/org.phosphor_works.Placement.Rules.xml
    data/dbus/org.phosphor_works.Placement.Screen.xml
    data/dbus/org.phosphor_works.Placement.Scrolling.xml
    data/dbus/org.phosphor_works.Placement.Settings.xml
    data/dbus/org.phosphor_works.Facet.xml
    data/dbus/org.phosphor_works.Placement.Shader.xml
    data/dbus/org.phosphor_works.Placement.Snap.xml
    data/dbus/org.phosphor_works.Placement.Tiling.xml
    data/dbus/org.phosphor_works.Placement.WindowDrag.xml
    data/dbus/org.phosphor_works.Placement.WindowTracking.xml
    data/dbus/org.phosphor_works.Placement.ZoneDetection.xml
    DESTINATION ${KDE_INSTALL_DBUSINTERFACEDIR}
)

# The default layouts, the Luau tiling algorithms and the scrolling templates
# are phosphor-engine-libs' data (its data/ tree). That tree installs them to
# the same suite folders when it is added as a subproject, so this package
# still ships them.

# PlasmaZones' host descriptor for the placement settings API. It declares
# that on KDE the placement settings live in PlasmaZones' config file, for a
# settings module that looks the host up through PhosphorConfig::HostDirectory,
# which reads this directory whether or not plasmazonesd is running. Installed
# as a directory with the *.json filter, like the data rules around it, so the
# descriptors at its top level that ship are the ones
# tools/validate-json-schemas.py checks and HostDirectory reads.
install(DIRECTORY data/placement-hosts/
    DESTINATION ${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/placement-hosts
    FILES_MATCHING PATTERN "*.json"
)

# Settings embeds whatsnew.json as a Qt resource at build time, so nothing in
# this repo reads the installed copy. It ships anyway as a packaging
# convenience: the release notes a distro or a downstream tool wants to quote
# are here in one file, rather than inside the settings binary's resource
# bundle.
install(FILES data/whatsnew.json
    DESTINATION ${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/${PLASMAZONES_APP_DIRECTORY_NAME}
)

# The shader packs (surface, animation, overlay and pointer) and the animation
# curves, from the pinned phosphor-shader-packs tree, each family in its
# subdirectory of ${KDE_INSTALL_DATADIR}/phosphor-works. Every app of the suite
# looks for them there under ${XDG_DATA_DIRS}, and a user's own packs and
# curves in ~/.local/share/phosphor-works win. A distribution packages
# phosphor-shader-packs once for every app and turns the install off here, so
# that two app packages never hold the same files.
option(PLASMAZONES_INSTALL_SHADER_PACKS
       "Install the shader packs and curves (off when the distribution packages phosphor-shader-packs on its own)" ON)
if(PLASMAZONES_INSTALL_SHADER_PACKS)
    phosphor_install_shader_packs()
endif()

# Install support report script
install(PROGRAMS ${PROJECT_SOURCE_DIR}/tools/plasmazones-report.sh
    DESTINATION ${KDE_INSTALL_BINDIR}
    RENAME plasmazones-report
)

# Icons come from the pinned branding release (cmake/PlasmaZonesDependencies.cmake):
# scalable and 16 to 512 px, in hicolor for dark themes and hicolor-light for
# light ones. Each installs under its app's ID, which is also its .desktop and
# AppStream id.
plasmazones_fetch_dependency(branding)
include(${branding_SOURCE_DIR}/cmake/PhosphorBranding.cmake)
phosphor_install_brand_icons(
    org.phosphor_works.PlasmaZones plasmazones
    org.phosphor_works.PlasmaZones.Editor plasmazones-editor
    org.phosphor_works.Facet plasmazones-settings
)

