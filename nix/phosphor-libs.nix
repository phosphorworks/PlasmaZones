# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The Phosphor libraries that PlasmaZones links, built on their own from the
# phosphor-libs commit that cmake/PlasmaZonesDependencies.cmake pins: the
# libraries, their headers and CMake packages, and the layer-shell plugin in
# Qt's plugin directory. package.nix gives the archive of that commit as src,
# and the archives that the commit pins (Luau, jsoncons) as archives.
#
# A derivation of its own, so that a change to PlasmaZones does not build the
# libraries again, and the Nix job of the shared CI caches it. PlasmaZones
# links it with -DPHOSPHOR_LIBS_INSTALLED=ON. The tests of the libraries run in
# phosphor-libs' own CI, as when PlasmaZones builds the tree: an app never
# builds the tests of a library. The inputs are those that the tree found in
# PlasmaZones' build, so the libraries are built with the same optional parts:
# KGlobalAccel (phosphor-shortcuts) with the KDE Frameworks.
{
  lib,
  stdenv,
  cmake,
  ninja,
  pkg-config,
  kdePackages,
  wayland-scanner,
  qt6,
  wayland,
  pipewire,
  vulkan-headers,
  src,
  version,
  archives,
  withKdeFrameworks ? true,
}:

stdenv.mkDerivation {
  pname = "phosphor-libs";
  inherit src version;

  nativeBuildInputs = [
    cmake
    ninja
    pkg-config
    # The top level of the tree, which an app's build does not run, needs ECM.
    kdePackages.extra-cmake-modules
    wayland-scanner
  ];

  buildInputs = [
    qt6.qtbase
    qt6.qtdeclarative
    qt6.qtshadertools
    qt6.qtsvg
    qt6.qtwayland
    wayland
    # phosphor-audio captures desktop monitor audio with libpipewire.
    pipewire
    # Qt declares QVulkanInstance only with the Vulkan headers present.
    vulkan-headers
  ]
  # An optional lookup, so phosphor-shortcuts builds its KGlobalAccel code.
  ++ lib.optional withKdeFrameworks kdePackages.kglobalaccel;

  # Libraries, and one program in bin/, phosphor-mcp-ipc, which needs no Qt
  # plugin.
  dontWrapQtApps = true;

  cmakeFlags = [
    "-DCMAKE_BUILD_TYPE=Release"
    "-DBUILD_TESTING=OFF"
    # Off, as when the tree is a subproject of this repository's build: the
    # package installer is for an app that installs packages, and needs libarchive.
    "-DPHOSPHOR_LIBS_PACKAGES=OFF"
    "-DPHOSPHOR_DEPS_ARCHIVES=${archives}"
    "-DKDE_INSTALL_QTPLUGINDIR=${placeholder "out"}/${qt6.qtbase.qtPluginPrefix}"
    "-DKDE_INSTALL_QMLDIR=${placeholder "out"}/${qt6.qtbase.qtQmlPrefix}"
  ];
}
