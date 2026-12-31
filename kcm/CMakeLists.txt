# PlasmaZones KCM (KDE Control Module)
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Minimal KCM: version info and launcher for Facet.
# All settings configuration is handled by the standalone Facet app.

add_subdirectory(about)

# Install category desktop file for System Settings subcategory
install(FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/data/settings-windowmanagement-plasmazones.desktop
    DESTINATION ${KDE_INSTALL_DATADIR}/systemsettings/categories
)
