// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// Every unit test runs as a PlasmaZones executable would: initialized as a
// PlasmaZones host (its app directory name and its settings extension) before
// main, where the executables do it at the top of theirs. It also gets the
// QML runtime fixes of the executables (PhosphorPaths::applyQmlRuntimeFixes),
// because many tests create a QML engine.
// plasmazones_finish_test_directory() (cmake/PlasmaZonesTestSupport.cmake)
// links this source into every test executable of a tests folder that calls
// it.

#include "common/hostsettings.h"

#include <PhosphorPaths/QmlRuntime.h>

namespace {
const bool s_hostInitialized = [] {
    PhosphorPaths::applyQmlRuntimeFixes();
    PlasmaZones::initPlasmaZonesHost();
    return true;
}();
} // namespace
