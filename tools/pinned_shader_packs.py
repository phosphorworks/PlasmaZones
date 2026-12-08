#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Find the shader packs and curves this checkout installs.

The packs and curves live in phosphorworks/phosphor-shader-packs, at the
commit cmake/PlasmaZonesDependencies.cmake pins. The checks that read them
without a configured build (the JSON schema gate, the pack prose rule and the
shared-param-text rule) find them here, the way tools/pinned_phosphor_libs.py
finds the library tree.

In order:

1. PHOSPHOR_SHADER_PACKS_DIR in the environment names the root of a
   phosphor-shader-packs checkout (the directory that holds packs/ and
   curves/), used as it is.
2. Otherwise the pinned archive, checked against its SHA-256 and unpacked once
   into .cache/phosphor-shader-packs/<commit>/ at the repository root, taken
   from PHOSPHOR_DEPS_ARCHIVES when that holds it and downloaded otherwise.

Run as a script it prints the root of the tree, for shell callers:

    packs=$(python3 tools/pinned_shader_packs.py)/packs

Stdlib only.
"""
from __future__ import annotations

import os
import sys
from pathlib import Path

from pinned_phosphor_libs import PinnedTreeError, pinned_tree

DEP = "phosphor-shader-packs"
OVERRIDE_ENV = "PHOSPHOR_SHADER_PACKS_DIR"
FAMILIES = ("surface", "animation", "overlay", "pointer")

__all__ = ["DEP", "FAMILIES", "OVERRIDE_ENV", "PinnedTreeError", "tree"]


def tree(repo: Path) -> Path:
    """The root of the phosphor-shader-packs tree for the checkout at `repo`."""
    override = os.environ.get(OVERRIDE_ENV)
    root = Path(override).resolve() if override else pinned_tree(repo, DEP, OVERRIDE_ENV)
    missing = [f for f in FAMILIES if not (root / "packs" / f / "shared").is_dir()]
    if missing or not (root / "curves").is_dir():
        raise PinnedTreeError(f"{root} is not a phosphor-shader-packs tree (it lacks packs/<family>/shared/ "
                              f"for {', '.join(missing) or 'no family'}, or curves/)")
    return root


def main() -> int:
    repo = Path(__file__).resolve().parent.parent
    try:
        print(tree(repo))
    except PinnedTreeError as e:
        print(f"pinned_shader_packs: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
