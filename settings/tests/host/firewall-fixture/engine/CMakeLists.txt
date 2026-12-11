# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The stand-in for a library tree that is not phosphor-libs: an engine
# library, and a shared QML module that links it, as
# org.phosphor.zonerendering does. The host links neither: it loads the
# shared QML modules at run time.

project(FakeEngine LANGUAGES CXX)

add_library(PhosphorFakeEngine STATIC "${FIXTURE_EMPTY_SOURCE}")
add_library(FakeQmlShared STATIC "${FIXTURE_EMPTY_SOURCE}")
target_link_libraries(FakeQmlShared PUBLIC PhosphorFakeEngine)
