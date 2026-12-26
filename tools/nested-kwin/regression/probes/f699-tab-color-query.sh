#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f699-tab-color-query: a tab's rule colors follow its window's keep-above and maximize state.
# Omitted from `run.sh all` until a public IPC query replaces the compositor-only
# Tiling.scrollTabColors bridge method.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
# Tiling.scrollTabColors is a compositor-only bridge method on the 4.0 placement socket with no
# public IPC query. Fail staging immediately instead of staging without assertions.
stage_fail "Tiling.scrollTabColors is compositor-only on 4.0 placement IPC and has no public query"
