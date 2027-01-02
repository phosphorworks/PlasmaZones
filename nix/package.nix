# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# nix/package.nix — PlasmaZones build recipe for Nix/nixpkgs
#
# This file is the *single source of truth* for how to build PlasmaZones
# under Nix. It is consumed by two callers:
#
#   1. flake.nix (in the repository root) — for `nix build` and `nix profile install`
#   2. nixpkgs (eventually) — once the package is submitted upstream
#
# HOW TO CALL THIS FILE
# ─────────────────────
# Always call it with the pkgs instance of the *host system*, never with the
# flake's own pinned nixpkgs. The KWin effect plugin embeds KWin's exact
# version string as its IID; KWin refuses to load any plugin whose IID does
# not match the running KWin binary — even across patch releases. Compiling
# against the wrong pkgs produces a plugin that silently fails to load.
#
#   # Correct (host pkgs — matches the running KWin):
#   pkgs.callPackage ./nix/package.nix { src = plasmazones-src; }
#
#   # Wrong (pinned pkgs — may not match the running KWin):
#   pinnedPkgs.callPackage ./nix/package.nix { ... }
#
# BUILD FLAGS
# ───────────
# We always pass -DPLASMAZONES_USE_KDE_FRAMEWORKS=ON. This enables:
#   • The KWin C++ effect plugin (kwin-effect/)
#   • The KDE System Settings module / KCM (kcm/)
#   • KGlobalAccel shortcut integration
# There is no reason to build without KDE frameworks on NixOS — the portable
# Qt-only mode exists for non-KDE compositors (Hyprland, Sway, GNOME). If
# you genuinely want the portable build, pass `withKdeFrameworks = false`.

{
  # -- Nixpkgs standard arguments injected by callPackage --
  lib,
  stdenv,
  callPackage,           # Builds the pinned phosphor-libs (nix/phosphor-libs.nix)
  fetchFromGitHub,       # Used when building from a pinned upstream release
  fetchurl,              # The pinned Luau and jsoncons archives (see `depsArchives`)
  linkFarm,              # Gathers them into one directory under their file names
  cmake,
  pkg-config,

  # -- Qt 6 --
  qt6,                   # The qt6 scope; we pull individual packages from it

  # -- Wayland --
  wayland,               # libwayland-client (runtime library linked into the binary)
  wayland-scanner,       # Code-gen tool: produces C bindings from Wayland protocol
                         # XMLs at build time (find_program(WAYLAND_SCANNER) in CMake)

  # -- KDE Frameworks 6 --
  kdePackages,           # The kdePackages scope for KF6 + Plasma

  # -- Vulkan headers (build-time, required by the daemon) --
  # The dma-buf thumbnail daemon path hard-requires the Vulkan SDK via
  # find_package(Vulkan REQUIRED) in plasmazones/src/CMakeLists.txt (dmabuftextureprovider.cpp
  # includes <vulkan/vulkan.h> unconditionally), so a daemon build without these
  # headers fails at configure time. The daemon also renders through Qt's Vulkan
  # RHI only, so it needs a Qt built with Vulkan (QT_FEATURE_vulkan, which the
  # configure checks), as nixpkgs' qtbase is.
  vulkan-headers,

  # -- Caller-supplied source --
  # When used from flake.nix the src is a fileset-scoped view of the repo root.
  # When used from nixpkgs it will be a fetchFromGitHub derivation.
  src,

  # -- Caller-supplied version --
  # Parsed once from CMakeLists.txt in flake.nix, where the flake `self` is
  # always a store path so the read is pure. Reading it here instead would force
  # an import-from-derivation (IFD) when nixpkgs builds from a fetchFromGitHub
  # src — which nixpkgs forbids. nixpkgs callers pass a literal version string.
  version,

  # -- Feature flags (nixpkgs-style, override with .override { }) --
  withKdeFrameworks ? true,  # Set false for the portable Qt-only build

  # LTO is OFF by default: every NixOS / Home-Manager / overlay consumer
  # rebuilds this package against their *host* pkgs (see overlays.nix), and LTO
  # adds 2-5× link time with no binary-cache reuse. Enable it only for the
  # cached release artifact via `.override { enableLTO = true; }`.
  enableLTO ? false,
}:

let
  # ── Source archives ──────────────────────────────────────────────────────
  # The phosphor-libs, phosphor-engine-libs, phosphor-mode-scrolling,
  # phosphor-mode-tiling and phosphor-components commits, the branding release
  # and the shader packs commit pinned (version, URL and SHA-256) in
  # cmake/PlasmaZonesDependencies.cmake. The build runs in the sandbox with no
  # network, so they are fetched here as fixed-output derivations and handed to
  # CMake as one directory (PHOSPHOR_DEPS_ARCHIVES in cmakeFlags), holding each
  # under the FILE name the pin gives it. CMake checks each archive against the
  # pin's hash again before unpacking it. The phosphor-libs archive is also the
  # source of the Phosphor libraries below.
  #
  # fetchurl, not fetchFromGitHub: the pin hashes the archive file itself, and
  # fetchurl's flat hash is that same SHA-256, where fetchFromGitHub would hash
  # the unpacked tree. The SRI value is the hex digest in base64. The hex form
  # sits in the comment beside it because check-conventions.py's dep-pins rule
  # reads it there, and fails when a URL, a hex hash or an SRI hash here stops
  # matching the pin. Bump all three together.
  phosphorLibsArchive = {
    name = "phosphor-libs-072cf53ac473a0bd7dd8164e7fa6a011f42a196c.tar.gz";
    path = fetchurl {
      url = "https://github.com/phosphorworks/phosphor-libs/archive/072cf53ac473a0bd7dd8164e7fa6a011f42a196c.tar.gz";
      # sha256 285b6f095c7ae1cf9ee4abac9dadc100cac35cea3cc1bc75f71c12516932c8ce
      hash = "sha256-KFtvCVx64c+e5Kusna3BAMrDXOo8wbx19xwSUWkyyM4=";
    };
  };
  depsArchives = linkFarm "plasmazones-deps-archives" [
    phosphorLibsArchive
    {
      name = "phosphor-branding-0.3.1.tar.gz";
      path = fetchurl {
        url = "https://github.com/phosphorworks/branding/releases/download/v0.3.1/phosphor-branding-0.3.1.tar.gz";
        # sha256 d6ec9261d4391148f5c21dfb02be410214d42ea675f1558a826042d63f495094
        hash = "sha256-1uySYdQ5EUj1wh37Ar5BAhTULqZ18VWKgmBC1j9JUJQ=";
      };
    }
    {
      name = "phosphor-shader-packs-d169d3ca3213acb2ccdfd3608eb3fb12663e199c.tar.gz";
      path = fetchurl {
        url = "https://github.com/phosphorworks/phosphor-shader-packs/archive/d169d3ca3213acb2ccdfd3608eb3fb12663e199c.tar.gz";
        # sha256 2f8b6b149d38b99062cb05a27c44689505258875072b4b22fe0e0852ab89df40
        hash = "sha256-L4trFJ04uZBiywWifERolQUliHUHK0si/g4IUquJ30A=";
      };
    }
    {
      name = "phosphor-components-7de49d94aeb0e34bdfa95fa5a8123073c1cd41ab.tar.gz";
      path = fetchurl {
        url = "https://github.com/phosphorworks/phosphor-components/archive/7de49d94aeb0e34bdfa95fa5a8123073c1cd41ab.tar.gz";
        # sha256 ad9f4f770f7d8dc20e05965b8c7ffd2f854b0946579ced879d35b437d92cb290
        hash = "sha256-rZ9Pdw99jcIOBZZbjH/9L4VLCUZXnO2HnTW0N9ksspA=";
      };
    }
    {
      name = "phosphor-engine-libs-8e0c30942249d03965f07f57960e26e51de44a92.tar.gz";
      path = fetchurl {
        url = "https://github.com/phosphorworks/phosphor-engine-libs/archive/8e0c30942249d03965f07f57960e26e51de44a92.tar.gz";
        # sha256 717d20c80aa32ac81c3e0acfa05f630490f13fc856ee82d523ff11dd0e38383c
        hash = "sha256-cX0gyAqjKsgcPgrPoF9jBJDxP8hW7oLVI/8R3Q44ODw=";
      };
    }
    {
      name = "phosphor-mode-scrolling-8466db98f3362b282402957b76ec11b4118b380f.tar.gz";
      path = fetchurl {
        url = "https://github.com/phosphorworks/phosphor-mode-scrolling/archive/8466db98f3362b282402957b76ec11b4118b380f.tar.gz";
        # sha256 eccac9df62b6b4b5e9979ab87ade3b8377b9e778b412f7f1e9a2e689e05ac789
        hash = "sha256-7MrJ32K2tLXpl5q4et47g3e553i0Evfx6aLmieBax4k=";
      };
    }
    {
      name = "phosphor-mode-tiling-2b82d26e4ed8dee9f978bed6dd501d5b594da63f.tar.gz";
      path = fetchurl {
        url = "https://github.com/phosphorworks/phosphor-mode-tiling/archive/2b82d26e4ed8dee9f978bed6dd501d5b594da63f.tar.gz";
        # sha256 b7c55b71ac2906380d47c7f931888b0611af8e6cfdf85b946fc0112b0a57aa3e
        hash = "sha256-t8VbcawpBjgNR8f5MYiLBhGvjmz9+FuUb8ARKwpXqj4=";
      };
    }
  ];

  # ── The Phosphor libraries ────────────────────────────────────────────────
  # Built on their own from the pinned phosphor-libs archive, with the Luau and
  # jsoncons archives that the pinned commit pins in its
  # cmake/PhosphorDependencies.cmake. A derivation of its own, so a change to
  # PlasmaZones does not build them again, and the Nix job of the shared CI
  # caches it (passthru.dependencies below).
  phosphorLibs = callPackage ./phosphor-libs.nix {
    inherit withKdeFrameworks;
    src = phosphorLibsArchive.path;
    # The pinned commit.
    version = lib.removeSuffix ".tar.gz" (lib.removePrefix "phosphor-libs-" phosphorLibsArchive.name);
    archives = linkFarm "phosphor-libs-deps-archives" [
      {
        name = "luau-0.745.tar.gz";
        path = fetchurl {
          url = "https://github.com/luau-lang/luau/archive/refs/tags/0.745.tar.gz";
          # sha256 53c22773bace6cabbabaead576fbc08d11a0317fce11a3dbf9d027dda6849248
          hash = "sha256-U8Inc7rObKu6uurVdvvAjRGgMX/OEaPb+dAn3aaEkkg=";
        };
      }
      {
        name = "jsoncons-1.10.0.tar.gz";
        path = fetchurl {
          url = "https://github.com/danielaparker/jsoncons/archive/refs/tags/v1.10.0.tar.gz";
          # sha256 c829350a2eece662beb378143e2ab1c1cbb07d703687bf168626665a8a7d8bc1
          hash = "sha256-yCk1Ci7s5mK+s3gUPiqxwcuwfXA2h78WhiZmWop9i8E=";
        };
      }
    ];
  };
in

stdenv.mkDerivation (finalAttrs: {
  pname = "plasmazones";

  # Version is supplied by the caller (parsed from CMakeLists.txt in flake.nix,
  # the single source of truth — see the `version` argument above).
  inherit version src;

  # ── Build inputs ──────────────────────────────────────────────────────────
  #
  # nativeBuildInputs: tools that run on the *build* machine during compilation
  #                    (cmake, pkg-config, code generators, Qt MOC/RCC/UIC).
  # buildInputs:       libraries that are linked into the final binary and
  #                    therefore need to match the *host* architecture.

  nativeBuildInputs = [
    cmake
    pkg-config
    kdePackages.extra-cmake-modules  # ECM: KDEInstallDirs, KDECMakeSettings, etc. (Qt6 only — the top-level alias was removed)
    wayland-scanner       # Code-gen tool; must be the build-machine binary

    # Qt 6 build tools — MOC (meta-object compiler), RCC (resource compiler),
    # UIC (UI compiler), and the shader/QML tooling. These are always native
    # because they produce architecture-independent generated sources.
    qt6.qttools           # lupdate, lrelease, qmlformat, qdbus6
    qt6.wrapQtAppsHook    # Wraps installed binaries so they find Qt plugins
                          # (QT_PLUGIN_PATH, QML2_IMPORT_PATH, etc.) at runtime
                          # without manual environment variable management.
  ]
  # KDE Frameworks bring their own CMake modules and code generators that
  # must run on the build machine. The KF6Config package imports KConfig's
  # code-generator tool when it is found, although PlasmaZones generates
  # nothing from it since its .kcfg schemas were removed.
  ++ lib.optionals withKdeFrameworks [
    kdePackages.kconfig   # KF6Config's CMake package and its generator tool
  ];

  buildInputs = [
    # ── The Phosphor libraries (nix/phosphor-libs.nix) ───────────────────────
    # Linked with -DPHOSPHOR_LIBS_INSTALLED=ON below. wrapQtAppsHook also puts
    # their Qt plugin directory, which holds the layer-shell plugin, on
    # QT_PLUGIN_PATH.
    phosphorLibs

    # ── Qt 6 runtime libraries ──────────────────────────────────────────────
    qt6.qtbase            # Core, Gui, Widgets, DBus — the Qt foundation
    qt6.qtdeclarative     # Qml, Quick, QuickControls2 — QML engine + runtime
    qt6.qtshadertools     # ShaderTools + ShaderToolsPrivate (QShaderBaker)
                          # Required for GPU shader compilation in the daemon
    qt6.qtsvg             # Svg module — used by the daemon and control module
    qt6.qtwayland         # WaylandClient + WaylandClientPrivate
                          # Direct Wayland protocol access (layer-shell overlays)

    # ── Wayland protocol library ─────────────────────────────────────────────
    # The CMakeLists does find_package(Wayland 1.21 REQUIRED COMPONENTS Client)
    # for the zwlr_layer_shell_v1 protocol implementation.
    wayland               # libwayland-client

    # ── Vulkan headers (build-time, required by the daemon) ───────────────────
    # Hard build requirement: the dma-buf thumbnail daemon path uses
    # find_package(Vulkan REQUIRED) (plasmazones/src/CMakeLists.txt) and includes
    # <vulkan/vulkan.h> unconditionally, so the daemon won't configure without
    # these. Only headers are needed — no runtime lib.
    vulkan-headers
  ]
  ++ lib.optionals withKdeFrameworks [
    # ── KDE Frameworks 6 ─────────────────────────────────────────────────────
    kdePackages.kconfig           # KConfig: dynamic workspaces read kwinrc and make the consented PerOutputVirtualDesktops write
    kdePackages.kcoreaddons       # KCoreAddons: KPluginFactory, KAboutData, etc.
    kdePackages.kcmutils          # KCMUtils: KDE System Settings module support
    kdePackages.kirigami          # Kirigami: runtime QML dependency of kcm/about/ui/main.qml (kcmutils propagates only qtdeclarative)
    kdePackages.kglobalaccel      # KGlobalAccel: system-wide keyboard shortcuts
    kdePackages.kcolorscheme      # KColorScheme: the KWin effect resolves the tab pills' theme colors

    # ── KWin (for the C++ effect plugin) ─────────────────────────────────────
    # The kwin-effect/ subdirectory compiles a plugin that is loaded directly
    # by KWin. KWin exposes a private Effects API that the plugin links against.
    # THIS IS THE CRITICAL DEPENDENCY: the plugin's IID embeds the exact KWin
    # version. If this kwin package doesn't match the running KWin, the plugin
    # will be silently rejected at runtime. See the comment at the top of this
    # file and the flake.nix header for the full explanation.
    kdePackages.kwin

    # ── Optional KDE extras ───────────────────────────────────────────────────
    # PlasmaActivities enables per-activity zone layouts. Only
    # phosphor-engine-libs/libs/phosphor-workspaces searches for it, with QUIET, so
    # the build succeeds without it.
    kdePackages.plasma-activities  # was: kactivities in KF5
  ];

  # ── CMake configuration flags ─────────────────────────────────────────────
  cmakeFlags = [
    # Always build Release — we never want debug symbols or assertions in a
    # production Nix package. (The devShell in flake.nix handles debug builds.)
    "-DCMAKE_BUILD_TYPE=Release"

    # KDE Frameworks integration: ON = full build with KWin effect + KCM + shortcuts.
    # This is what we always want on NixOS/KDE Plasma. The flag name comes
    # directly from the CMakeLists option(PLASMAZONES_USE_KDE_FRAMEWORKS ...).
    "-DPLASMAZONES_USE_KDE_FRAMEWORKS=${if withKdeFrameworks then "ON" else "OFF"}"

    # Always build the KWin effect when KDE Frameworks are enabled.
    # The effect is the visual overlay drawn by KWin during window drags.
    "-DPLASMAZONES_BUILD_KWIN_EFFECT=${if withKdeFrameworks then "ON" else "OFF"}"

    # Disable the test suite during package builds. Tests require a running
    # Wayland compositor and cannot pass in the Nix sandbox. They can be run
    # manually in the devShell with `cmake -DBUILD_TESTING=ON`.
    "-DBUILD_TESTING=OFF"

    # Disable developer tools (shader-render CLI, etc.) — not needed in packages.
    "-DPLASMAZONES_BUILD_TOOLS=OFF"

    # LTO (Link-Time Optimization): opt-in, default OFF (see `enableLTO` above).
    # In Nix the toolchain is consistent so LTO is safe, but it is expensive for
    # the host-pkgs rebuild that every module/overlay consumer performs.
    "-DPLASMAZONES_ENABLE_LTO=${if enableLTO then "ON" else "OFF"}"

    # Install Qt/KWin plugins into *this package's* $out — never into another
    # derivation's store path. The previous value here was
    #   ${qt6.qtbase}/lib/qt6/plugins
    # an absolute path into the read-only qtbase output. A derivation may only
    # write under its own $out, so the KWin effect silently never landed in the
    # closure (the daemon ran, but zone overlays never appeared).
    #
    # `qtbase.qtPluginPrefix` is the relative "lib/qt-6/plugins" path that every
    # Qt 6 package on NixOS uses. The effect therefore installs to:
    #   $out/lib/qt-6/plugins/kwin/effects/plugins/kwin_effect_plasmazones.so
    # The running KWin discovers it because NixOS adds each system-profile
    # package's lib/qt-6/plugins to QT_PLUGIN_PATH (the package is placed in
    # environment.systemPackages by the NixOS module). This is the canonical
    # NixOS plugin layout — the same approach quickshell uses for its QML/plugins.
    "-DKDE_INSTALL_QTPLUGINDIR=${placeholder "out"}/${qt6.qtbase.qtPluginPrefix}"

    # The pinned archives (`depsArchives` above), for the offline build the
    # sandbox requires.
    "-DPHOSPHOR_DEPS_ARCHIVES=${depsArchives}"

    # Link the Phosphor libraries of `phosphorLibs` where they are installed,
    # instead of building the pinned tree and installing a private copy.
    "-DPHOSPHOR_LIBS_INSTALLED=ON"
  ];

  # Every derivation that the package builds from pinned sources and that is
  # not PlasmaZones itself: the Phosphor libraries and the archives. The Nix
  # job of the shared CI caches it.
  passthru = {
    inherit phosphorLibs;
    dependencies = linkFarm "plasmazones-dependencies" [
      {
        name = "phosphor-libs";
        path = phosphorLibs;
      }
      {
        name = "archives";
        path = depsArchives;
      }
    ];
  };

  # ── Post-install fixups ───────────────────────────────────────────────────
  #
  # wrapQtAppsHook (added via nativeBuildInputs above) automatically wraps
  # every executable under $out/bin so that:
  #   • QT_PLUGIN_PATH includes the Qt plugin directories
  #   • QML2_IMPORT_PATH / QML_IMPORT_PATH includes the QML module directories
  #   • XDG_DATA_DIRS includes $out/share so KDE service discovery works
  #
  # For KDE specifically, the KCM (System Settings module) also needs
  # kbuildsycoca6 to be run *after install* on the user's machine to register
  # the new .desktop service file. This is a runtime step, not a build step.
  # Both modules do it: the NixOS module via system.userActivationScripts, the
  # Home Manager module via a home.activation entry.
  postInstall = ''
    # placement.so, the split placement mode modules (placement-snapping.so,
    # placement-tiling.so, placement-scrolling.so), and the shared
    # phosphor-components, phosphor-design and phosphor-settings translation
    # catalogs belong to the standalone Facet and mode packages. Remove the
    # subproject copies so PlasmaZones does not conflict with them while
    # keeping plasmazones.so and facet-abi.txt.
    rm -f "$out/${qt6.qtbase.qtPluginPrefix}/phosphor-works/control/placement.so" \
          "$out/${qt6.qtbase.qtPluginPrefix}/phosphor-works/control/placement-snapping.so" \
          "$out/${qt6.qtbase.qtPluginPrefix}/phosphor-works/control/placement-tiling.so" \
          "$out/${qt6.qtbase.qtPluginPrefix}/phosphor-works/control/placement-scrolling.so" \
          "$out"/share/phosphor-works/translations/phosphor-components_*.qm \
          "$out"/share/phosphor-works/translations/phosphor-design_*.qm \
          "$out"/share/phosphor-works/translations/phosphor-settings_*.qm
  '';

  # ── Metadata ──────────────────────────────────────────────────────────────
  meta = with lib; {
    description = "Window snapping, tiling and scrolling for KDE Plasma";
    longDescription = ''
      PlasmaZones gives every monitor on KDE Plasma one of three window
      placement modes. Snapping drops windows into zones you drew, the way
      FancyZones does on Windows. Tiling places them automatically with a
      bundled Luau algorithm. Scrolling arranges them as columns on
      an endless strip, modeled on the niri compositor, so opening a window
      never resizes the ones already open.

      It ships GLSL shader effects on zone overlays, window decoration packs,
      animations and per-application window rules. It also provides per-monitor
      and per-virtual-desktop assignments, a KWin effect plugin and a System
      Settings module. The standalone Mullion app edits snapping layouts and
      scrolling templates.

      The daemon (plasmazonesd) runs as a systemd user service and communicates
      over a local placement IPC socket. The command-line tool (plasmazonesctl)
      is a standalone Qt application. The standalone Facet app hosts the
      PlasmaZones settings module.
    '';
    homepage = "https://github.com/phosphorworks/PlasmaZones";
    # GPL-3.0-or-later for the app, daemon, control module and KCM;
    # LGPL-2.1-or-later for the bundled Phosphor component libraries.
    # MIT and BSL-1.0 for the bundled Luau runtime and jsoncons headers, which
    # are compiled into the shipped objects, BSD-3-Clause for the vibrancy block in
    # the installed surface packs' shared/surface_color.glsl, CC0-1.0 for
    # configuration files, and OFL-1.1 for the fonts Manrope and JetBrains Mono,
    # which Phosphor.Design compiles in. Same set the RPM spec's License tag
    # names, and for the same reason it records there.
    license = with licenses; [ gpl3Plus lgpl21Plus mit boost bsd3 cc0 hpndSellVariant ofl ];
    maintainers = [ ];   # Add your nixpkgs handle here when submitting upstream
    platforms = [ "x86_64-linux" "aarch64-linux" ];

    # PlasmaZones is Wayland-only. Plasma 6 dropped X11 as a session target
    # and the layer-shell overlays used for zone rendering have no X11 equivalent.
    # The CMakeLists explicitly states "Wayland-only" in comments.
  };
})
