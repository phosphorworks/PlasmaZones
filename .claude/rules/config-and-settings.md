---
paths:
  - "libs/plasmazones-core/src/config/**"
  - "libs/plasmazones-core/src/common/hostsettings*"
  - "settings/**"
  - "plasmazones/src/**"
---

<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Configuration, settings and schema migrations

## Settings that change

- A setting renamed or restructured within one schema version uses the new key. Losing the old value and falling back
  to the default is expected.
- Never add migration code for a renamed key or deprecated setting inside one schema version.
- Never write an empty string to clear an obsolete key on save.
- Never read a fallback or legacy group when the primary group is empty.

## Schema version migrations

A bump of `ConfigSchemaVersion` is the only place migrations belong:

- The migration chain lives in `libs/plasmazones-core/src/config/`. The engine runtime only declares keys;
  `initPlasmaZonesHost()` wires `ConfigSchemaVersion` and `ConfigMigration::ensureJsonConfig` through
  `setConfigMigrationHost()`.
- Add one migration function per version in `configmigration_v<N>.cpp`, named for the target version, and one
  `MigrationStep` entry in `configmigration.cpp`.
- Mutate the whole JSON root in place and write the new `_version`.
- Keep frozen legacy group and key names in `legacyconfigkeys.h`, for migration code only.
- Prefix any scratch key left at the config root with an underscore so engine runtime saves preserve it.
- `test_configmigration_golden` runs real configs from every version against recorded golden output. Keep recorded
  outputs intact.
- `ensureJsonConfig()` runs the chain at startup. Never add ad-hoc fallback reads outside a migration function.

## Settings, keys and shortcuts

- `ISettings` is the interface and `Settings` implements it with `PhosphorConfig::Store` over `PhosphorConfig::IBackend`
  (default `JsonBackend` at `~/.config/phosphor-works/plasmazones/config.json`). `ConfigDefaults` holds defaults.
- Every config group and key string comes from a `ConfigDefaults::` accessor (`snappingBehaviorGroup()`,
  `enabledKey()`), never an inline `QStringLiteral("...")`. Version 2 groups are dot paths matching the UI (for example
  `"Snapping.Behavior.ZoneSpan"`).
- Host-only KWin and `plasmazonesd` settings (per-output desktop consent, stock shortcut takeover, Rendering GPU,
  Focused animation mode) live in `libs/plasmazones-core/src/common/hostsettings.{h,cpp}` via `HostSettingsExtension`
  and `HostSettings::registerWith` (called on daemon `init()`).
- Use the `plasmazones:add-setting` skill to add an engine setting across all six files in `phosphor-engine-libs`.
- Use `PhosphorShortcuts::IBackend` and `ShortcutManager` for shortcuts. Never call KGlobalAccel directly.
