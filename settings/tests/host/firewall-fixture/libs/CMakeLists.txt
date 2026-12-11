# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The stand-in for phosphor-libs: a library that links Qt and another library
# of the tree, in a subdirectory.

project(FakeLibs LANGUAGES CXX)

add_library(PhosphorFakeBase STATIC "${FIXTURE_EMPTY_SOURCE}")
target_link_libraries(PhosphorFakeBase PUBLIC Qt6::FakeCore)
add_library(PhosphorFakeControl STATIC "${FIXTURE_EMPTY_SOURCE}")
add_library(PhosphorFakeControl::PhosphorFakeControl ALIAS PhosphorFakeControl)
target_link_libraries(PhosphorFakeControl PUBLIC PhosphorFakeBase)
