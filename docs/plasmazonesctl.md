<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# plasmazonesctl reference

This page lists the commands of `plasmazonesctl` and each function and event of the PlasmaZones daemon. It is for the writers of scripts and of key binds.

<!-- phosphor-ipc-reference makes this page. Do not edit it. -->

## Synopsis

```text
plasmazonesctl [--socket PATH] TARGET FUNCTION [VALUE...] [options]
plasmazonesctl [--socket PATH] COMMAND [args]
```

## Description

`plasmazonesctl` controls a running `plasmazonesd` through its IPC socket. A key bind can run it, and so can a script.

The daemon has the functions in groups, which are the targets. `plasmazonesctl list` prints them, and `plasmazonesctl help TARGET` describes one.

Most functions that change something fail with `SESSION_LOCKED` while the session is locked. The text of a function tells what a locked session changes.

TARGET FUNCTION invokes a function on a target and prints its return value. Events the target sends to the call go to stderr.

## Commands

| Command | Meaning |
| --- | --- |
| `call <target>.<fn> [VALUE...] [options]` | The same as TARGET FUNCTION. |
| `list [--all]` | Print every registered target id, one per line. With --all, print each function with its arguments. |
| `schema <target>` | Pretty-print the target's JSON Schema. |
| `subscribe <target>.<event>... [options]` | Print each event as one line of JSON until Ctrl+C. '\<target\>.\*' is each event of the target. |
| `batch [--keep-going]` | Read one call from each line of stdin, as TARGET FUNCTION \[VALUE...\]. Stop at the first error, or go on with --keep-going. |
| `help [<target>[.<name>]]` | Describe a target, a function or an event. Without one, print the usage text. |
| `completion bash\|zsh\|fish` | Print the script that completes this program in the shell. |

## Options

### Options of a call

| Option | Meaning |
| --- | --- |
| `--arg NAME=VALUE, -a NAME=VALUE` | Give an argument by its name. |
| `--string NAME=VALUE` | The same, and VALUE is text. |
| `--timeout SECONDS` | Wait that long, 0 without a limit. The default is the time of the function, else 2 seconds. |
| `--` | The words after it are values. |
| `--help, -h` | Describe the function. It does not run. |

### Options of subscribe

| Option | Meaning |
| --- | --- |
| `--count N` | End after N events. |
| `--timeout SECONDS` | End after that time. It is an error when the N events did not come. |
| `--initial` | Print the state first, for events whose schema has a query. |
| `--reconnect` | Wait for the server, and subscribe again after an end. |

### Options of the output

| Option | Meaning |
| --- | --- |
| `--compact` | Print JSON on one line. |
| `--field PATH` | Print a part of the result, such as items.0.name. |
| `--quiet` | Print only errors. |

### Other options

| Option | Meaning |
| --- | --- |
| `--socket PATH, -s PATH` | Talk to the socket at PATH. |

## Functions and events

### assignments

#### assignments.list

```text
plasmazonesctl assignments list
```

The assignments. One whose rule is off is in the list too.

Result: array. One entry for each assignment.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID of the screen. |
| `desktop` | integer | The number of the desktop. Without it, each desktop. |
| `activity` | string | The ID of the activity. Without it, each activity. |
| `mode` | string | `snapping`, `tiling` or `scrolling`. |
| `layout` | string | The ID in `layouts`, or `none`. Without it, the one of a wider assignment, or the default one. |
| `template` | string | The same for a screen that scrolls. |
| `source` | string | `saved`, or `session` until the host stops. |

The function also works while the session is locked.

#### assignments.states

```text
plasmazonesctl assignments states
```

The live assignment state of each effective screen on its active desktop. The event changed tells another assignment or algorithm in effect. Another layout of a mode that does not run there, or a mode that the user turns on or off, brings the event rules.changed or settings.changed. The events desktops.changed, layouts.changed and placement.windowsChanged tell another desktop, name or number of windows.

Result: array. One ScreenStateInfo entry for each effective screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID of the screen. |
| `desktop` | integer | The active desktop of the screen, or 0 without a desktop manager. |
| `activity` | string | The active activity ID, or empty without activities. |
| `mode` | string | `snapping`, `tiling`, `scrolling`, or `off` where the user turned the placement off. |
| `assignedMode` | string | The mode of the assignment, which runs when the placement is on. |
| `layoutsAvailable` | boolean | Whether layouts are available on the screen. |
| `layoutId` | string | The resolved snapping layout ID, or empty. |
| `layoutName` | string | The display name of `layoutId`, or empty. |
| `snappingLayoutId` | string | The raw cascade snapping layout ID (`none`, ID, or empty). |
| `layoutIdExplicit` | boolean | Whether the saved exact context pins the snapping layout. |
| `algorithmId` | string | The resolved tiling algorithm ID (`none`, ID, or empty). |
| `algorithmName` | string | The display name of `algorithmId`, or empty. |
| `algorithmIdExplicit` | boolean | Whether the saved exact context pins the algorithm. |
| `scrollingTemplateId` | string | The raw cascade scrolling template ID (`none`, ID, or empty). |
| `scrollingTemplateName` | string | The display name of `scrollingTemplateId`, or empty. |
| `scrollingTemplateExplicit` | boolean | Whether the saved exact context pins the template. |
| `activeScrollingTemplateId` | string | The resolved scrolling template ID in use, or empty. |
| `activeAlgorithmId` | string | The algorithm that tiles, or empty when nothing tiles. |
| `tiledWindowCount` | integer | The live tiled window count. Missing when no tiling engine runs on the screen. |

The function also works while the session is locked.

#### assignments.resolve

```text
plasmazonesctl assignments resolve [screen] [desktop] [activity]
```

What places the windows of a screen. The event changed tells another answer in the current activity. No event tells that an empty `screen` is another one, because placement.focusChanged tells only another window.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |
| `desktop` | integer; at least 0; optional | The number. 0 is the one that the screen shows. |
| `activity` | string; optional | The ID. Empty is the current one. |

Result: object. The entry in effect.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID of the screen. |
| `desktop` | integer | The number of the desktop. |
| `activity` | string | The ID of the activity. It is missing without activities. |
| `mode` | string | `snapping`, `tiling` or `scrolling`. |
| `layout` | string | The ID in `layouts`, or `none` when nothing places them. It is missing in the mode `scrolling`. |
| `template` | string | The same for the mode `scrolling`. It is missing in each other mode. |
| `source` | string | `saved`, `session`, or `default` without an assignment. |
| `enabled` | boolean | False where nothing places windows because the user turned the placement off for this screen, desktop or activity. A desktop where only tiling or scrolling is off snaps, and `mode` stays the assigned one. `layoutsAvailable` of `states` tells about the main switches of all modes. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `INVALID_ARG` | The desktop is less than 0. |

The function also works while the session is locked.

#### assignments.apply

```text
plasmazonesctl assignments apply <changes> [sessionOnly]
```

Changes assignments, all of them or none, and then moves the windows.

| Argument | Value | Description |
| --- | --- | --- |
| `changes` | array | Objects with `screen`, `desktop` and `activity`, as `list` has them, and `mode` with `layout` or `template`, or `clear` as true. Without `desktop` or `activity`, it is for each one. `none` is no layout. Without a layout, it is the one of a wider assignment for the mode, or the default one. For the session, a saved assignment is wider. |
| `sessionOnly` | boolean; optional | Until the host stops. The saved assignments stay. |

Result: object. The state after it.

| Field | Value | Description |
| --- | --- | --- |
| `revision` | integer | The one of the last event `changed`. |

| Error | Meaning |
| --- | --- |
| `INVALID_ARG` | A change is wrong. The detail has its position in `index` and its member in `path`. No change was made. |
| `WRITE_FAILED` | The file was not written. No change was made. |

While the session is locked, the call fails.

#### assignments.choose

```text
plasmazonesctl assignments choose <screen> <desktop> <activity> <mode> [layout]
```

Gives a desktop the mode that the user picks, and turns the placement on where the user turned it off for this desktop. A choice of only the mode goes past a lock of the layout.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID. Empty is the screen with the focus. |
| `desktop` | integer; at least 0 | The number. 0 is the one that the screen shows. |
| `activity` | string | The ID. Empty is each one, except where the current one has an assignment of its own. |
| `mode` | string; one of: snapping, tiling, scrolling | The mode. |
| `layout` | string; optional | The layout, the algorithm or the template for the mode. `none` is none of them. Empty keeps the one that the desktop has. |

Result: object. The entry in effect.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID of the screen. |
| `desktop` | integer | The number of the desktop. |
| `activity` | string | The ID of the activity. It is missing without activities. |
| `mode` | string | `snapping`, `tiling` or `scrolling`. |
| `layout` | string | The ID in `layouts`, or `none` when nothing places them. It is missing in the mode `scrolling`. |
| `template` | string | The same for the mode `scrolling`. It is missing in each other mode. |
| `source` | string | `saved`, `session`, or `default` without an assignment. |
| `enabled` | boolean | False where nothing places windows because the user turned the placement off for this screen, desktop or activity. A desktop where only tiling or scrolling is off snaps, and `mode` stays the assigned one. `layoutsAvailable` of `states` tells about the main switches of all modes. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `INVALID_ARG` | There is no such desktop, activity, mode or layout. |
| `REFUSED` | The `reason` is in the detail. With `mode_off`, `screen_off`, `activity_off`, `mode_rule` or `wrong_value`, nothing changed. With `no_layout`, the assignment is saved with the mode tiling, but the desktop has no algorithm. It snaps until it gets one. |
| `WRITE_FAILED` | The file was not written. No change was made. The `reason` is `not_saved`. |

The value is saved. While the session is locked, the call fails.

#### assignments.slots

```text
plasmazonesctl assignments slots
```

The layouts of the number keys.

Result: object. For each mode, an object from the number to the ID of the layout.

| Field | Value | Description |
| --- | --- | --- |
| `snapping` | object | Layouts with zones. |
| `tiling` | object | Algorithms. |
| `scrolling` | object | Templates. |

The function also works while the session is locked.

#### assignments.setSlots

```text
plasmazonesctl assignments setSlots <changes>
```

Changes the layouts of the number keys, all of them or none.

| Argument | Value | Description |
| --- | --- | --- |
| `changes` | array | Objects with `mode`, `slot` from 1 to 9, and `layout`, or `clear` as true. A template is a `layout` too. |

Result: object. The same as from `slots`.

| Field | Value | Description |
| --- | --- | --- |
| `snapping` | object | Layouts with zones. |
| `tiling` | object | Algorithms. |
| `scrolling` | object | Templates. |

| Error | Meaning |
| --- | --- |
| `INVALID_ARG` | A change is wrong. The detail has its position in `index` and its member in `path`. No change was made. |
| `WRITE_FAILED` | The file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### assignments.applySlot

```text
plasmazonesctl assignments applySlot <mode> <slot> [screen]
```

Gives the layout of a number key, and its mode, to the desktop that the screen shows. A user setting decides whether it is saved.

| Argument | Value | Description |
| --- | --- | --- |
| `mode` | string; one of: snapping, tiling, scrolling | The mode of the layout. |
| `slot` | integer; from 1 to 9 | The number. |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The entry in effect.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID of the screen. |
| `desktop` | integer | The number of the desktop. |
| `activity` | string | The ID of the activity. It is missing without activities. |
| `mode` | string | `snapping`, `tiling` or `scrolling`. |
| `layout` | string | The ID in `layouts`, or `none` when nothing places them. It is missing in the mode `scrolling`. |
| `template` | string | The same for the mode `scrolling`. It is missing in each other mode. |
| `source` | string | `saved`, `session`, or `default` without an assignment. |
| `enabled` | boolean | False where nothing places windows because the user turned the placement off for this screen, desktop or activity. A desktop where only tiling or scrolling is off snaps, and `mode` stays the assigned one. `layoutsAvailable` of `states` tells about the main switches of all modes. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `INVALID_ARG` | There is no such mode or number. |
| `EMPTY_SLOT` | The number has no layout for the mode. |
| `REFUSED` | The mode is off, the layout is locked or gone. The detail has the `reason`. |
| `WRITE_FAILED` | The file was not written. No change was made. |

While the session is locked, the call fails.

#### assignments.changed

```text
plasmazonesctl subscribe assignments.changed
```

The assignments of a screen changed, or another one is in effect on one of its desktops in the current activity, or the user turned the placement on or off there. The event also comes when the algorithm that tiles changes. `states` and `resolve` have what is in effect.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `revision` grows by one with each event. `screens` has the IDs of the screens. |

This is an event. With `--initial`, the state comes from `assignments.list`.

#### assignments.slotsChanged

```text
plasmazonesctl subscribe assignments.slotsChanged
```

A number key has another layout.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `revision` grows by one with each event. |

This is an event. With `--initial`, the state comes from `assignments.slots`.

### daemon

#### daemon.quit

```text
plasmazonesctl daemon quit
```

Ends the program that places the windows, after the answer.

| Error | Meaning |
| --- | --- |
| `NOT_SUPPORTED` | The program does not have it. |

The function also works while the session is locked.

#### daemon.report

```text
plasmazonesctl daemon report [sinceMinutes]
```

Makes a report of the program for its developers. No event tells another answer, because the program makes it only for this call.

| Argument | Value | Description |
| --- | --- | --- |
| `sinceMinutes` | integer in min; at least 0; optional | The age of its oldest log line. 0 is the default. |

Result: string. The report, as a text.

| Error | Meaning |
| --- | --- |
| `NOT_SUPPORTED` | The program does not have it. |
| `INVALID_ARG` | The number is negative. |
| `BUSY` | Another report is not ready yet. |
| `CALL_FAILED` | The program cannot make it. |
| `UNAVAILABLE` | The program stops. |

While the session is locked, the call fails. The answer can take 120 seconds.

### desktops

#### desktops.list

```text
plasmazonesctl desktops list
```

The virtual desktops, in their order.

Result: array. One entry for each desktop.

| Field | Value | Description |
| --- | --- | --- |
| `number` | integer | From 1. |
| `id` | string | Stays when the desktop moves. Empty without IDs. |
| `name` | string | The name. |
| `current` | array | The IDs of the screens that show it. |

The function also works while the session is locked.

#### desktops.activities

```text
plasmazonesctl desktops activities
```

The activities.

Result: object. The activities of the desktop environment.

| Field | Value | Description |
| --- | --- | --- |
| `available` | boolean | Whether the desktop environment can have activities. |
| `current` | string | The ID of the current activity. |
| `activities` | array | Objects with id, name and icon. |

The function also works while the session is locked.

#### desktops.changed

```text
plasmazonesctl subscribe desktops.changed
```

The desktops changed, or a screen shows another one.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `revision` grows by one with each event. |

This is an event. With `--initial`, the state comes from `desktops.list`.

#### desktops.activitiesChanged

```text
plasmazonesctl subscribe desktops.activitiesChanged
```

An activity came or went, or another one is current. A new name or icon alone can send it later, with the next query.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `current` is the ID of the current activity. |

This is an event. With `--initial`, the state comes from `desktops.activities`.

### layouts

#### layouts.list

```text
plasmazonesctl layouts list [kind]
```

The layouts, in the order for the user.

| Argument | Value | Description |
| --- | --- | --- |
| `kind` | string; one of: , zones, template, algorithm; optional | Empty is each kind. |

Result: array. One entry for each layout, with what a preview needs. An algorithm has more members, which tell what it supports.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID for each argument `layout` or `template`. |
| `kind` | string | `zones`, `template` or `algorithm`. |
| `name` | string | The name. |
| `description` | string | Only when it has one. |
| `zones` | array | The preview: x, y, width and height from 0 to 1, and `zoneNumber`. |
| `hidden` | boolean | Whether the layout picker leaves it out. |
| `autoAssign` | boolean | Whether new windows go to an empty zone. |
| `aspectRatio` | string | The class of the screens that it is for. |
| `isSystem` | boolean | Whether it comes with the program. |

| Error | Meaning |
| --- | --- |
| `INVALID_ARG` | There is no such kind. |

The function also works while the session is locked.

#### layouts.get

```text
plasmazonesctl layouts get <id>
```

One layout with everything that its file has. For an algorithm, it is the preview with the saved settings. The event changed has the ID of a layout that changed. For an algorithm, another number of windows in the settings brings the event settings.changed.

| Argument | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |

Result: object. The members of the layout, and `kind`.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |
| `kind` | string | `zones`, `template` or `algorithm`. |
| `name` | string | The name. |

| Error | Meaning |
| --- | --- |
| `NO_LAYOUT` | There is no such layout. |

The function also works while the session is locked.

#### layouts.save

```text
plasmazonesctl layouts save <layout>
```

Replaces the layout with the same ID, or makes a new one. Of an algorithm, only the gaps, `overlayDisplayMode` and the allowed screens, desktops and activities can change.

| Argument | Value | Description |
| --- | --- | --- |
| `layout` | object | All of the layout, as `get` gives it. Without an `id`, it is a new one with zones, or a template with the `kind` `template`. A member that is left out gets its default. Of a layout with zones, `description`, `showZoneNumbers`, `defaultOrder`, `minAspectRatio`, `maxAspectRatio`, `hiddenFromSelector` and `autoAssign` stay. Of an algorithm, leave out `zones`: it is a preview, and an old one is `READ_ONLY`. A zone with the ID of a zone in another layout gets a new ID. |

Result: object. The layout, as from `get`.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |
| `kind` | string | `zones`, `template` or `algorithm`. |
| `name` | string | The name. |

| Error | Meaning |
| --- | --- |
| `INVALID_ARG` | The layout is wrong, or no layout has the ID. The detail has the place in `path`, for example `zones[1].name`. No change was made. |
| `READ_ONLY` | A client cannot change this member of an algorithm. The detail has its name in `path`. |
| `WRITE_FAILED` | The file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### layouts.setFlags

```text
plasmazonesctl layouts setFlags <id> <flags>
```

Changes the switches of a layout, all of the given ones or none. `aspectRatio` of a layout of the program makes a file of the user.

| Argument | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |
| `flags` | object | `hidden` and `autoAssign` as a bool, and `aspectRatio` as `any`, `standard`, `ultrawide`, `super-ultrawide` or `portrait`. An algorithm has only `hidden`, and a template has none. |

Result: object. The entry of the layout in `list`.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |
| `hidden` | boolean | Whether the layout picker leaves it out. |
| `autoAssign` | boolean | Whether new windows go to an empty zone. |
| `aspectRatio` | string | The class of the screens that it is for. |

| Error | Meaning |
| --- | --- |
| `NO_LAYOUT` | There is no such layout. |
| `INVALID_ARG` | A switch is wrong. The detail has its name in `path`. No change was made. |
| `WRITE_FAILED` | The file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### layouts.duplicate

```text
plasmazonesctl layouts duplicate <id>
```

Makes a copy, which each screen, desktop and activity can use.

| Argument | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |

Result: object. The copy, as from `get`.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |
| `kind` | string | `zones`, `template` or `algorithm`. |
| `name` | string | The name. |

| Error | Meaning |
| --- | --- |
| `NO_LAYOUT` | There is no such layout. |
| `READ_ONLY` | It is an algorithm. |
| `WRITE_FAILED` | The file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### layouts.remove

```text
plasmazonesctl layouts remove <id>
```

Deletes the file of the user. A changed layout of the program is then as the program has it.

| Argument | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |

Result: any value. Nothing.

| Error | Meaning |
| --- | --- |
| `NO_LAYOUT` | There is no such layout. |
| `READ_ONLY` | The program owns it, and it has no file of the user. |
| `WRITE_FAILED` | The file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### layouts.importFile

```text
plasmazonesctl layouts importFile <path>
```

Makes a layout or a template from a file. It gets a new ID when the ID is in use, and a template always does. A layout is then for each screen, desktop and activity, and it is not hidden. A long name is cut. A wrong value that the format of the file allows is repaired or left out, as with each layout file.

| Argument | Value | Description |
| --- | --- | --- |
| `path` | string | The absolute path. |

Result: object. The layout, as from `get`.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |
| `kind` | string | `zones`, `template` or `algorithm`. |
| `name` | string | The name. |

| Error | Meaning |
| --- | --- |
| `INVALID_ARG` | The path is not absolute. |
| `FILE_ERROR` | The file cannot be read, or it does not have the format of a layout. |
| `WRITE_FAILED` | The file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### layouts.exportFile

```text
plasmazonesctl layouts exportFile <id> <path>
```

Writes a layout or a template to a file, and replaces one that is there.

| Argument | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |
| `path` | string | The absolute path. |

Result: any value. Nothing.

| Error | Meaning |
| --- | --- |
| `NO_LAYOUT` | There is no such layout. |
| `INVALID_ARG` | The path is not absolute, or it is an algorithm. |
| `FILE_ERROR` | The file was not written. |

While the session is locked, the call fails.

#### layouts.edit

```text
plasmazonesctl layouts edit [id] [screen] [kind]
```

Starts the layout editor of the host. A host with the capability `editor` has one.

| Argument | Value | Description |
| --- | --- | --- |
| `id` | string; optional | The layout to open. Empty opens the editor as it is. |
| `screen` | string; optional | The screen to edit for. The editor of a template does not use it. |
| `kind` | string; one of: , zones, template, algorithm; optional | The kind of the layout. `template` without an ID opens a new template, and the other kinds need an ID. |

Result: any value. Nothing.

| Error | Meaning |
| --- | --- |
| `NO_LAYOUT` | There is no such layout. |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `INVALID_ARG` | The kind is wrong. |
| `NO_EDITOR` | The host has no editor, or it did not start. |

While the session is locked, the call fails.

#### layouts.changed

```text
plasmazonesctl subscribe layouts.changed
```

Layouts came, went or changed, or the preview in the summary of an algorithm did. A new order alone sends no event.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `revision` grows by one with each event. `changed` and `removed` have IDs. |

This is an event. With `--initial`, the state comes from `layouts.list`.

### modes

#### modes.list

```text
plasmazonesctl modes list
```

Loaded placement mode descriptors, fallback mode ID, advertised host capabilities, and rejected plugin diagnostics.

Result: object. Loaded placement modes and host discovery diagnostics.

| Field | Value | Description |
| --- | --- | --- |
| `modes` | array | Loaded placement mode descriptors ordered by (order, id). |
| `fallbackModeId` | string | Canonical ID of the fallback mode, or empty when none. |
| `hostCapabilities` | array | Host capabilities advertised to mode plugins. |
| `rejectedPlugins` | array; not in a reduced answer | Diagnostics for skipped plugin files. The host omits this field while locked. |

While the session is locked, the function does less.

#### modes.state

```text
plasmazonesctl modes state [screen] [modeId]
```

Runtime state, presets, and overview actions of a placement mode on a screen.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The screen ID. Empty uses the focused screen. |
| `modeId` | string; optional | Canonical mode ID. Empty uses the screen's active mode. |

Result: object. Mode state snapshot for the screen.

| Field | Value | Description |
| --- | --- | --- |
| `modeId` | string | Canonical mode ID, or empty when modeless. |
| `screen` | string | Resolved effective screen ID. |
| `active` | boolean | Whether this mode currently owns the screen. |
| `enabled` | boolean | Whether this mode's global switch is on. |
| `state` | object | Structured engine state from queryModeState(). |
| `presets` | array | Available presets for the screen. |
| `overviewActions` | array | Overview actions declared by the mode. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `INVALID_ARG` | An argument is invalid. The detail names the argument. |
| `MODE_UNAVAILABLE` | The requested placement mode is not loaded or is disabled. |

The function also works while the session is locked.

#### modes.invoke

```text
plasmazonesctl modes invoke <actionId> [params] [modeId] [screen]
```

Invoke a named action on a placement mode engine.

| Argument | Value | Description |
| --- | --- | --- |
| `actionId` | string | The mode action identifier to invoke. |
| `params` | object; optional | Optional JSON object of action parameters. |
| `modeId` | string; optional | Canonical mode ID. Empty uses the screen's active mode. |
| `screen` | string; optional | The screen ID. Empty uses the focused screen. |

Result: object. Structured action result.

| Field | Value | Description |
| --- | --- | --- |
| `modeId` | string | Canonical mode ID that handled the action. |
| `actionId` | string | Invoked action identifier. |
| `screen` | string | Resolved effective screen ID, or empty. |
| `handled` | boolean | True when the mode engine handled the action. |
| `result` | object | Raw result payload returned by invokeModeAction(). |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `INVALID_ARG` | An argument is invalid. The detail names the argument. |
| `MODE_UNAVAILABLE` | The requested placement mode is not loaded or is disabled. |
| `REFUSED` | The engine refuses the action. The detail holds `reason` when set. |
| `WRONG_MODE` | The target placement mode is not active on the screen. |
| `NO_WINDOW` | No target window exists for the action. |
| `NOT_SUPPORTED` | The target placement mode does not handle the action. |

While the session is locked, the call fails.

#### modes.setScreenMode

```text
plasmazonesctl modes setScreenMode <screen> <modeId> [desktop] [activity] [sessionOnly]
```

Assign a screen context to any loaded placement mode by canonical mode ID.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string | The screen ID. Empty uses the focused screen. |
| `modeId` | string | Canonical mode ID of a loaded placement mode. |
| `desktop` | integer; at least 0; optional | Virtual desktop number. 0 uses the screen's current desktop. |
| `activity` | string; optional | Activity ID. Empty applies to all activities. |
| `sessionOnly` | boolean; optional | Keep the mode switch in memory for this session only. |

Result: object. Applied mode assignment summary.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Resolved effective screen ID. |
| `desktop` | integer | Resolved virtual desktop number. |
| `activity` | string | Assigned activity ID, or empty when applied to all activities. |
| `modeId` | string | Assigned canonical mode ID. |
| `activeModeId` | string | Live active mode ID on the screen after applying. |
| `sessionOnly` | boolean | Whether the assignment was session-only. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `INVALID_ARG` | An argument is invalid. The detail names the argument. |
| `MODE_UNAVAILABLE` | The requested placement mode is not loaded or is disabled. |
| `REFUSED` | The engine refuses the action. The detail holds `reason` when set. |
| `UNAVAILABLE` | Required placement assignment services are unavailable. |
| `WRITE_FAILED` | The assignment file could not be written. |

While the session is locked, the call fails.

#### modes.changed

```text
plasmazonesctl subscribe modes.changed
```

The loaded mode registry, mode enablement, or active screen membership changed.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `revision` grows by one with each event. |

This is an event. With `--initial`, the state comes from `modes.list`.

#### modes.stateChanged

```text
plasmazonesctl subscribe modes.stateChanged
```

A screen's active placement mode or mode state changed.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `screen` is the screen ID and `modeId` is its active mode. |

This is an event. With `--initial`, the state comes from `modes.state`.

### overlay

#### overlay.show

```text
plasmazonesctl overlay show [screen]
```

Shows the zones of a screen until hide(). With the setting for it, each monitor shows its zones.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen has no zones, or the user turned snapping off. |
| `REFUSED` | The overlay cannot show there. |

The value is temporary. While the session is locked, the call fails.

#### overlay.hide

```text
plasmazonesctl overlay hide
```

Hides the zones.

The value is temporary. The function also works while the session is locked.

#### overlay.highlight

```text
plasmazonesctl overlay highlight <zones>
```

Highlights only these zones where the overlay shows them, in place of the zones of another client. It ends when the connection closes.

| Argument | Value | Description |
| --- | --- | --- |
| `zones` | array of string | The IDs of the zones. An empty list ends the highlight of this client. |

| Error | Meaning |
| --- | --- |
| `NO_ZONE` | No layout has one of the zones. |

The value is temporary. While the session is locked, the call fails.

### placement

#### placement.status

```text
plasmazonesctl placement status
```

The state of the placement engine and of its host.

Result: object. The state.

| Field | Value | Description |
| --- | --- | --- |
| `running` | boolean | True. |
| `locked` | boolean | The session is locked. |
| `api` | object | `major` and `minor` of this interface. |
| `host` | object | `name` and `version` of the program, for a report. |
| `inProcess` | boolean | The host is the compositor. |
| `capabilities` | array | The optional parts that the host has. |
| `revision` | integer | The one of the last event `windowsChanged`. |
| `tilingEnabled` | boolean | A screen tiles or scrolls now. |
| `managedScreens` | array | The IDs of the screens that tile or scroll. |
| `scrollingEnabled` | boolean | The setting for scrolling is on. |
| `scrollingScreens` | array | The IDs of the screens that scroll. |
| `screens` | array | The IDs of the screens, with the parts of a split monitor. |
| `focusedWindow` | string | The ID of the window with the focus. |
| `modes` | array | Summaries of loaded placement modes in descriptor order. |
| `activeModeByScreen` | object | Active placement mode ID keyed by effective screen ID. |

The function also works while the session is locked.

#### placement.windows

```text
plasmazonesctl placement windows [filter]
```

The windows that the engine places, the free ones on a desktop with zones, and the ones that wait for a monitor that is off.

| Argument | Value | Description |
| --- | --- | --- |
| `filter` | object; optional | `screen` is an ID, and empty for the screen with the focus. `desktop` is a number, and 0 for the one that the screen shows. Without a member, the list has every one. |

Result: array. One entry for each window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID for each argument `windowId`. |
| `appId` | string | The ID of the app. |
| `desktopFile` | string | The name of the desktop file of the app. |
| `title` | string; not in a reduced answer | The title. An event while the session is locked has an empty one. |
| `screen` | string | The ID of its screen. With the state `waiting`, the ID of a monitor that is off. |
| `desktop` | integer | The number of its desktop, from 1. 0 is every desktop. |
| `desktops` | array | Only for a window on some of the desktops: all of their numbers. |
| `state` | string | `snapped`, `tiled`, `floating`, `free` for a window in no zone, or `waiting` on a monitor that is off. |
| `zones` | array | The IDs of its zones. |
| `geometry` | object | x, y, width and height, as the compositor reported them last. |
| `floating` | boolean | Whether it floats. |
| `urgent` | boolean | Whether it asks for attention. |

| Error | Meaning |
| --- | --- |
| `INVALID_ARG` | The filter is wrong. The detail names the member. |

While the session is locked, the function does less.

#### placement.window

```text
plasmazonesctl placement window <windowId>
```

One window. The event windowsChanged tells its changes, but not one of only the geometry. For `active`, the event focusChanged tells another window.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID for each argument `windowId`. |
| `appId` | string | The ID of the app. |
| `desktopFile` | string | The name of the desktop file of the app. |
| `title` | string; not in a reduced answer | The title. An event while the session is locked has an empty one. |
| `screen` | string | The ID of its screen. With the state `waiting`, the ID of a monitor that is off. |
| `desktop` | integer | The number of its desktop, from 1. 0 is every desktop. |
| `desktops` | array | Only for a window on some of the desktops: all of their numbers. |
| `state` | string | `snapped`, `tiled`, `floating`, `free` for a window in no zone, or `waiting` on a monitor that is off. |
| `zones` | array | The IDs of its zones. |
| `geometry` | object | x, y, width and height, as the compositor reported them last. |
| `floating` | boolean | Whether it floats. |
| `urgent` | boolean | Whether it asks for attention. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | windows() has no such window. |

While the session is locked, the function does less.

#### placement.zones

```text
plasmazonesctl placement zones [screen]
```

The zones of a screen on the desktop that it shows. The event windowsChanged tells other windows in them. Other zones bring the event assignments.changed, layouts.changed, desktops.changed or settings.changed. Another free area brings the event screens.changed, and other gaps bring the event settings.changed, layouts.changed or rules.changed. No event comes when the gaps of only one monitor change, because settings.changed has only the settings that settings.get gives. Ask again after such a change. No event tells that an empty `screen` is another one, because placement.focusChanged tells only another window.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: array. One entry for each zone. Empty on a screen without zones.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID of the zone. |
| `number` | integer | From 1. |
| `geometry` | object | x, y, width and height, without the gaps. |
| `windows` | array | The IDs of its windows. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |

The function also works while the session is locked.

#### placement.tiles

```text
plasmazonesctl placement tiles [screen]
```

The windows of a screen that tiles or scrolls, where the engine puts them.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: array. One entry for each window. Empty on a screen with zones.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID of the window. |
| `geometry` | object | x, y, width and height. All 0 for a floating window. |
| `floating` | boolean | Whether it floats. |
| `monocle` | boolean | Whether it is one of several that fill the screen. |
| `maximized` | boolean | Whether it goes to the edges of the screen. |
| `focused` | boolean | Whether it has the focus of this screen. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |

The function also works while the session is locked.

#### placement.shortcuts

```text
plasmazonesctl placement shortcuts
```

The actions that a key can start, in the order for the user.

Result: array. One entry for each action.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID of the action. |
| `group` | string | The name of its group. |
| `label` | string | Its name. |
| `description` | string | What it does. |
| `templateDescription` | string | What it does on a screen with a scrolling template. |
| `mode` | string | Where it works: `all`, `snapping`, `tiling`, `scrolling`, `layouts` or `managed`. |
| `sequences` | array | Each key sequence that starts it. Empty without one. |

The function also works while the session is locked.

#### placement.activate

```text
plasmazonesctl placement activate <windowId>
```

Asks the compositor to give a window the focus.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |

While the session is locked, the call fails.

#### placement.setFloating

```text
plasmazonesctl placement setFloating <windowId> <floating>
```

Takes a window out of the layout, or puts it back.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |
| `floating` | boolean | True takes it out. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |
| `floating` | boolean | Its new state. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The user turned the mode of the screen off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.toggleFloating

```text
plasmazonesctl placement toggleFloating <windowId>
```

Takes a window out of the layout, or puts it back.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |
| `floating` | boolean | Its new state. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The user turned the mode of the screen off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.moveToZone

```text
plasmazonesctl placement moveToZone <windowId> <zone> [screen]
```

Puts a window into a zone, in the layout for its desktop.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |
| `zone` | any value | The number of the zone from 1, or its ID. |
| `screen` | string; optional | The ID of the screen. Empty is the one of the window, or the one with the ID. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |
| `zones` | array | The IDs of its zones. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen has no zones, or the user turned snapping off. |
| `NO_ZONE` | There is no such zone. |
| `INVALID_ARG` | An argument is wrong. The detail names it. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.moveToDesktop

```text
plasmazonesctl placement moveToDesktop <windowId> <desktop>
```

Asks the compositor to move a window. The event windowsChanged tells when it is there.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |
| `desktop` | integer; at least 1 | The number of the desktop. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `NO_DESKTOP` | There is no such desktop. |

While the session is locked, the call fails.

#### placement.swap

```text
plasmazonesctl placement swap <windowId> <otherWindowId>
```

Lets two windows change their places. Both snap, or both tile on one screen.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |
| `otherWindowId` | string | The ID of the other window, or `active`. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | They have other modes, or the screen scrolls. |
| `INVALID_ARG` | An argument is wrong. The detail names it. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.restoreSize

```text
plasmazonesctl placement restoreSize
```

Takes the window with the focus out of its place, with its own size. A floating window that was tiled goes back.

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The user turned the mode of the screen off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.promote

```text
plasmazonesctl placement promote <windowId>
```

Makes a window the first tile of its screen.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The screen does not tile, or the user turned tiling off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.focusDirection

```text
plasmazonesctl placement focusDirection <direction> [screen]
```

Gives the next window in a direction the focus. When the focus is on another screen, it goes to a window of this one.

| Argument | Value | Description |
| --- | --- | --- |
| `direction` | string; one of: left, right, up, down, next, previous | Where the next window is. |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The window that gets the focus.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The user turned the mode of the screen off. |
| `INVALID_ARG` | An argument is wrong. The detail names it. |
| `NO_TARGET` | No window is there. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.resizeStep

```text
plasmazonesctl placement resizeStep <windowId> <edges> <dx> <dy>
```

Moves the edges of a window, and what is next to them.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |
| `edges` | array of string; each one of: left, right, top, bottom | One edge, or two that meet in a corner. |
| `dx` | integer in px | The distance to the right. |
| `dy` | integer in px | The distance to the bottom. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The user turned the mode of the screen off. |
| `INVALID_ARG` | An argument is wrong. The detail names it. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.snapAll

```text
plasmazonesctl placement snapAll [screen]
```

Puts each window that is in no zone into an empty one.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen has no zones, or the user turned snapping off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.resnap

```text
plasmazonesctl placement resnap [screen]
```

Puts the windows in zones back to the size of their zones.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen has no zones, or the user turned snapping off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.retile

```text
plasmazonesctl placement retile [screen]
```

Places the windows of a screen again.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen has zones, or the user turned its mode off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### placement.toggleTiling

```text
plasmazonesctl placement toggleTiling [screen]
```

Changes the mode of a screen between `snapping` and `tiling`. A screen that scrolls changes to `tiling`. A user setting decides whether it is saved. A desktop that is off comes on, and its mode is then always saved. With the `reason` `no_layout`, the assignment can have the mode `tiling`, but nothing tiles.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The new mode.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID of the screen. |
| `mode` | string | The mode. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |
| `WRITE_FAILED` | The file was not written. No change was made. The `reason` is `not_saved`. |

While the session is locked, the call fails.

#### placement.setDropProxy

```text
plasmazonesctl placement setDropProxy <screen> <proxy>
```

Registers a picture of the windows on a monitor, which takes the windows that the user drops on it. It ends when the connection closes.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID of the monitor. Empty is the one with the focus. |
| `proxy` | object | The place of the picture and of its cells. The keys are the ones of PhosphorProtocol::Service::DropProxyKey. |

Result: object. The screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such monitor. |
| `ACCESS_DENIED` | Another client gave the one of this monitor. |
| `INVALID_ARG` | An argument is wrong. The detail names it. |

While the session is locked, the call fails.

#### placement.clearDropProxy

```text
plasmazonesctl placement clearDropProxy [screen]
```

Ends setDropProxy().

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID of the monitor. Empty is the one with the focus. |

Result: object. The screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such monitor. |
| `ACCESS_DENIED` | Another client gave the one of this monitor. |
| `INVALID_ARG` | An argument is wrong. The detail names it. |

While the session is locked, the call fails.

#### placement.statusChanged

```text
plasmazonesctl subscribe placement.statusChanged
```

The status changed. A change of only `focusedWindow` or `revision` sends no event.

| Argument | Value | Description |
| --- | --- | --- |
| `status` | object | The result of status(). |

This is an event. With `--initial`, the state comes from `placement.status`.

#### placement.windowsChanged

```text
plasmazonesctl subscribe placement.windowsChanged
```

Windows came, went or changed. A change of only the geometry sends no event.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `revision` grows by one with each event. `changed` has the windows, as windows() gives them, and `removed` has IDs. A title comes only while the session is not locked. |

This is an event. With `--initial`, the state comes from `placement.windows`.

#### placement.focusChanged

```text
plasmazonesctl subscribe placement.focusChanged
```

Another window has the focus.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `windowId` is the window, and `screen` is its screen. |

This is an event. With `--initial`, the state comes from `placement.status`.

#### placement.tilesChanged

```text
plasmazonesctl subscribe placement.tilesChanged
```

The answer of tiles() is another one for a screen.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `screen` is the ID of the screen. |

This is an event. With `--initial`, the state comes from `placement.tiles`.

#### placement.shortcutsChanged

```text
plasmazonesctl subscribe placement.shortcutsChanged
```

The answer of shortcuts() is another one.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | An empty object. |

This is an event. With `--initial`, the state comes from `placement.shortcuts`.

### rules

#### rules.status

```text
plasmazonesctl rules status
```

The state of the rules, without their content.

Result: object. The state.

| Field | Value | Description |
| --- | --- | --- |
| `revision` | integer | The one of the last event `changed`. |
| `count` | integer | How many there are. |
| `persisted` | boolean | False when the file does not have the last change since the start of the host. |
| `windowRulesHeldOnRenumber` | boolean | Whether the last new numbers of the desktops left the rules for windows as they are. |

The function also works while the session is locked.

#### rules.list

```text
plasmazonesctl rules list
```

The rules in their order. A match can hold the title of a window. The event changed tells another answer.

Result: array. One entry for each rule.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID of the rule. |
| `name` | string | The name for the user. |
| `enabled` | boolean | Whether it is on. |
| `priority` | integer | The highest one wins. |
| `match` | object | What it is for. |
| `actions` | array | What it does. |
| `managed` | boolean | True for a rule of the program, and missing for each other one. A client cannot change it. |

While the session is locked, the call fails.

#### rules.get

```text
plasmazonesctl rules get <id>
```

One rule. The event changed has the ID of a rule that changed.

| Argument | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |

Result: object. The rule.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID of the rule. |
| `name` | string | The name for the user. |
| `enabled` | boolean | Whether it is on. |
| `priority` | integer | The highest one wins. |
| `match` | object | What it is for. |
| `actions` | array | What it does. |
| `managed` | boolean | True for a rule of the program, and missing for each other one. A client cannot change it. |

| Error | Meaning |
| --- | --- |
| `NO_RULE` | There is no such rule. |

While the session is locked, the call fails.

#### rules.save

```text
plasmazonesctl rules save <rule>
```

Replaces the rule with the same ID, or makes a new one.

| Argument | Value | Description |
| --- | --- | --- |
| `rule` | object | All of the rule, as `get` gives it. Without an `id`, it is a new one. Without the others, it is on, its priority is 0 and it has no name. |

Result: object. The rule.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID of the rule. |
| `name` | string | The name for the user. |
| `enabled` | boolean | Whether it is on. |
| `priority` | integer | The highest one wins. |
| `match` | object | What it is for. |
| `actions` | array | What it does. |
| `managed` | boolean | True for a rule of the program, and missing for each other one. A client cannot change it. |

| Error | Meaning |
| --- | --- |
| `INVALID_ARG` | The rule is wrong, or no rule has the ID. The detail has the place in `path`, for example `actions[1]`. No change was made. |
| `WRITE_FAILED` | The file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### rules.setEnabled

```text
plasmazonesctl rules setEnabled <id> <enabled>
```

Turns a rule on or off.

| Argument | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |
| `enabled` | boolean | Whether it is on. |

Result: object. The rule.

| Field | Value | Description |
| --- | --- | --- |
| `id` | string | The ID of the rule. |
| `name` | string | The name for the user. |
| `enabled` | boolean | Whether it is on. |
| `priority` | integer | The highest one wins. |
| `match` | object | What it is for. |
| `actions` | array | What it does. |
| `managed` | boolean | True for a rule of the program, and missing for each other one. A client cannot change it. |

| Error | Meaning |
| --- | --- |
| `NO_RULE` | There is no such rule. |
| `WRITE_FAILED` | The file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### rules.remove

```text
plasmazonesctl rules remove <id>
```

Deletes a rule.

| Argument | Value | Description |
| --- | --- | --- |
| `id` | string | The ID. |

Result: object. Nothing.

| Error | Meaning |
| --- | --- |
| `NO_RULE` | There is no such rule. |
| `WRITE_FAILED` | The file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### rules.changed

```text
plasmazonesctl subscribe rules.changed
```

Rules came, went, changed or have another order, or the status changed.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `revision` grows by one with each event. `changed` and `removed` have IDs, and both are empty for a new order or status. `persisted` is false when the file was not written. |

This is an event. With `--initial`, the state comes from `rules.status`.

### screens

#### screens.list

```text
plasmazonesctl screens list
```

The monitors, with their parts.

Result: array. One entry for each monitor.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID for each argument `screen`. |
| `output` | string | The name of the connector. |
| `name` | string | The name for the user. |
| `geometry` | object | x, y, width and height. |
| `availableGeometry` | object | The area without the panels. |
| `primary` | boolean | Whether it is the primary screen. |
| `pixelSize` | object | Width and height in device pixels, when known or estimated. |
| `pixelSizeKnown` | boolean | Whether `pixelSize` comes from an accepted report or seed. |
| `stripAxis` | string | The configured scrolling strip axis (`horizontal` or `vertical`) from settings and geometry. Excludes per-desktop and per-activity rules. The reply omits it when geometry is empty under Auto. |
| `parts` | array | The parts of a split monitor, each with its ID, index, name, region from 0 to 1, geometry, availableGeometry, primary, pixelSize, pixelSizeKnown and stripAxis. |

The function also works while the session is locked.

#### screens.get

```text
plasmazonesctl screens get <screen>
```

One monitor, or one part of a monitor. The event changed has the ID of a monitor that changed. No event tells that an empty `screen` is another one, because placement.focusChanged tells only another window.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID. Empty is the screen with the focus. |

Result: object. The monitor, with `parts`, or the part, with `monitor`.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID for each argument `screen`. |
| `output` | string | The name of the connector. |
| `name` | string | The name for the user. |
| `geometry` | object | x, y, width and height. |
| `availableGeometry` | object | The area without the panels. |
| `primary` | boolean | Whether it is the primary screen. |
| `pixelSize` | object | Width and height in device pixels, when known or estimated. |
| `pixelSizeKnown` | boolean | Whether `pixelSize` comes from an accepted report or seed. |
| `stripAxis` | string | The configured scrolling strip axis (`horizontal` or `vertical`) from settings and geometry. Excludes per-desktop and per-activity rules. The reply omits it when geometry is empty under Auto. |
| `parts` | array | The parts of a split monitor, each with its ID, index, name, region from 0 to 1, geometry, availableGeometry, primary, pixelSize, pixelSizeKnown and stripAxis. |
| `monitor` | string | Only for a part: the ID of its monitor. |
| `index` | integer | Only for a part: its number in the ID. |
| `region` | object | Only for a part: its share of the monitor, from 0 to 1. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. |

The function also works while the session is locked.

#### screens.setVirtual

```text
plasmazonesctl screens setVirtual <screen> <parts>
```

Splits a monitor into parts, or removes the split.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID of the monitor. Empty is the one with the focus. |
| `parts` | array | Two or more objects with `region` ({x, y, width, height} from 0 to 1), and optionally `name`. The position in the list is the number in the ID. An empty list removes the split. |

Result: object. The monitor.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | The ID for each argument `screen`. |
| `output` | string | The name of the connector. |
| `name` | string | The name for the user. |
| `geometry` | object | x, y, width and height. |
| `availableGeometry` | object | The area without the panels. |
| `primary` | boolean | Whether it is the primary screen. |
| `pixelSize` | object | Width and height in device pixels, when known or estimated. |
| `pixelSizeKnown` | boolean | Whether `pixelSize` comes from an accepted report or seed. |
| `stripAxis` | string | The configured scrolling strip axis (`horizontal` or `vertical`) from settings and geometry. Excludes per-desktop and per-activity rules. The reply omits it when geometry is empty under Auto. |
| `parts` | array | The parts of a split monitor, each with its ID, index, name, region from 0 to 1, geometry, availableGeometry, primary, pixelSize, pixelSizeKnown and stripAxis. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. |
| `INVALID_ARG` | The parts are wrong. The detail names the entry and its member. |
| `WRITE_FAILED` | The settings file was not written. The old parts stay. |

The value is saved. While the session is locked, the call fails.

#### screens.changed

```text
plasmazonesctl subscribe screens.changed
```

Monitors came, went or changed, or a split changed.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `revision` grows by one with each event. `changed` and `removed` have the IDs of monitors. |

This is an event. With `--initial`, the state comes from `screens.list`.

### settings

#### settings.get

```text
plasmazonesctl settings get [keys]
```

The values in effect.

| Argument | Value | Description |
| --- | --- | --- |
| `keys` | array; optional | The names. An empty list gives all of them. |

Result: object. The value for each name. A color that follows the theme is the one of the theme. While the session is locked, a setting that can have a path is not in it.

| Error | Meaning |
| --- | --- |
| `NO_KEY` | No setting has the name. The detail has it in `key`. |
| `INVALID_ARG` | A name is no text. |

While the session is locked, the function does less.

#### settings.schema

```text
plasmazonesctl settings schema [keys]
```

What each setting takes. No event tells another answer, because it stays the same while the program runs.

| Argument | Value | Description |
| --- | --- | --- |
| `keys` | array; optional | The names. An empty list gives all of them. |

Result: object. For each name, an object with the `type`, the `default`, `min` and `max` for a range, and `values` for a list of the good ones. `readOnly` is true for one that `set` refuses, and `preview` is true for one that `preview` takes.

| Error | Meaning |
| --- | --- |
| `NO_KEY` | No setting has the name. The detail has it in `key`. |
| `INVALID_ARG` | A name is no text. |

The function also works while the session is locked.

#### settings.set

```text
plasmazonesctl settings set <values>
```

Changes the settings and writes them, all of them or none.

| Argument | Value | Description |
| --- | --- | --- |
| `values` | object | The new value for each name. Of the two names of a color, the one with `Raw` counts. |

Result: object. The value in effect for each name.

| Error | Meaning |
| --- | --- |
| `NO_KEY` | No setting has the name. The detail has it in `key`. |
| `INVALID_ARG` | A setting does not take its value. The detail has its name in `path`. No change was made. |
| `WRITE_FAILED` | A file was not written. No change was made. |

The value is saved. While the session is locked, the call fails.

#### settings.preview

```text
plasmazonesctl settings preview <values>
```

Uses the values and writes them to no file. It ends at `endPreview`, when the connection closes, or when `set` or a change of the file gives one of its settings another value. `preview` in the schema tells which settings it takes.

| Argument | Value | Description |
| --- | --- | --- |
| `values` | object | The value for each name. They replace the last preview. |

Result: any value. Nothing.

| Error | Meaning |
| --- | --- |
| `NO_KEY` | No setting has the name. The detail has it in `key`. |
| `INVALID_ARG` | A setting does not take its value. The detail has its name in `path`. No change was made. |
| `BUSY` | Another client has a preview. |

The value is temporary. While the session is locked, the call fails.

#### settings.endPreview

```text
plasmazonesctl settings endPreview
```

Uses the values of the file again.

Result: any value. Nothing.

| Error | Meaning |
| --- | --- |
| `BUSY` | Another client has a preview. |

The value is temporary. While the session is locked, the call fails.

#### settings.status

```text
plasmazonesctl settings status
```

What the engine took from its files.

Result: object. The state.

| Field | Value | Description |
| --- | --- | --- |
| `revision` | integer | The one of the last event `changed`. |
| `applied` | array | The last event `applied` of each file. |

The function also works while the session is locked.

#### settings.runningWindows

```text
plasmazonesctl settings runningWindows
```

The windows that the compositor has, to choose one for a rule. No event tells another answer, because the program asks the compositor only for this call.

Result: array. One entry for each window.

| Field | Value | Description |
| --- | --- | --- |
| `appId` | string | The program. |
| `title` | string | The title. |
| `windowClass` | string | The class that a rule compares. |

| Error | Meaning |
| --- | --- |
| `NO_COMPOSITOR` | No compositor is there, or it does not answer. |
| `UNAVAILABLE` | The program stops. |

While the session is locked, the call fails.

#### settings.changed

```text
plasmazonesctl subscribe settings.changed
```

Settings have other values. After an unlock, it also names the ones that an answer left out.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `revision` grows by one with each event. `keys` has the names. `get` has the values. |

This is an event. With `--initial`, the state comes from `settings.get`.

#### settings.applied

```text
plasmazonesctl subscribe settings.applied
```

The engine read a file of settings with another content.

| Argument | Value | Description |
| --- | --- | --- |
| `file` | object | `file` is its name, `revision` grows by one with each event, and `hash` is the SHA-256 of the bytes. `errors` has the `key` and the `reason` of each value that is not in effect: `refused` when the default is, `changed` when another value is, and `unreadable` with an empty key for the whole file. Of an object, only the numbers and switches that the setting keeps are compared, and nothing of `motionProfileTree`. |

This is an event. With `--initial`, the state comes from `settings.status`.

### strip

#### strip.get

```text
plasmazonesctl strip get [screen]
```

The strip of a screen that scrolls.

| Argument | Value | Description |
| --- | --- | --- |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The strip.

| Field | Value | Description |
| --- | --- | --- |
| `model` | object | Every column with its tiles, and the part that shows, in pixels along the strip. The keys are the ones of PhosphorProtocol::Service::StripModelKey. |
| `visible` | array | The tiles that show, each with `zoneNumber`, and with x, y, width and height from 0 to 1. |
| `blueprint` | object | The columns of the template: `total` and `used`. |
| `presets` | object | `columnWidths` and `windowHeights` for the shortcuts, from 0 to 1. |
| `groups` | array | The groups of linked columns. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |

The function also works while the session is locked.

#### strip.focus

```text
plasmazonesctl strip focus <column> [screen]
```

Gives a column the focus.

| Argument | Value | Description |
| --- | --- | --- |
| `column` | integer; at least 0 | The `index` of the column in the model. |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The column with the focus.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |
| `column` | integer | Its index. Not there when the focus went to a screen that does not scroll. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `NO_COLUMN` | There is no such column. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.focusStep

```text
plasmazonesctl strip focusStep <delta> [screen]
```

Gives the next column the focus. At the end of the strip, it can go to the next monitor.

| Argument | Value | Description |
| --- | --- | --- |
| `delta` | integer; one of: -1, 1 | 1 for the next column, and -1 for the one before. |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The column with the focus.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |
| `column` | integer | Its index. Not there when the focus went to a screen that does not scroll. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `INVALID_ARG` | The number is not 1 or -1. |
| `NO_TARGET` | Nothing more is there. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.moveColumn

```text
plasmazonesctl strip moveColumn <from> <to> [screen]
```

Moves a column to the place of another one.

| Argument | Value | Description |
| --- | --- | --- |
| `from` | integer; at least 0 | The `index` of the column in the model. |
| `to` | integer; at least 0 | Its new index. |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `NO_COLUMN` | There is no such column. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.moveToTab

```text
plasmazonesctl strip moveToTab <windowId> <column>
```

Moves a window into a column of its screen, as a tab.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |
| `column` | integer; at least 0 | The `index` of the column in the model. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `NO_COLUMN` | There is no such column. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.scroll

```text
plasmazonesctl strip scroll <delta> [screen]
```

Moves the view by one step of the setting, and not the focus.

| Argument | Value | Description |
| --- | --- | --- |
| `delta` | integer; one of: -1, 1 | 1 for a step to the end, and -1 for one to the start. |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `INVALID_ARG` | The number is not 1 or -1. |
| `NO_TARGET` | Nothing more is there. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.scrollPixels

```text
plasmazonesctl strip scrollPixels <pixels> [screen]
```

Moves the view, and not the focus.

| Argument | Value | Description |
| --- | --- | --- |
| `pixels` | integer in px | The distance to the end. A negative one goes to the start. |
| `screen` | string; optional | The ID. Empty is the screen with the focus. |

Result: object. The screen.

| Field | Value | Description |
| --- | --- | --- |
| `screen` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_SCREEN` | There is no such screen. A split monitor has only its parts. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `NO_TARGET` | Nothing more is there. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.toggleMaximizeToEdges

```text
plasmazonesctl strip toggleMaximizeToEdges <windowId>
```

Maximizes the column of a window to the edges of the screen, or ends that, as the maximize button of a window. `maximized` tells the state.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.toggleMaximizeColumn

```text
plasmazonesctl strip toggleMaximizeColumn <windowId>
```

Gives the column of a window the whole width of the strip with the gaps, or ends that. `maximized` does not change.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.link

```text
plasmazonesctl strip link <windowId> <delta>
```

Links the column of a window with the next one or the one before, so that they move together.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |
| `delta` | integer; one of: -1, 1 | 1 for the next column, and -1 for the one before. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `INVALID_ARG` | The number is not 1 or -1. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.unlink

```text
plasmazonesctl strip unlink <windowId>
```

Takes the column of a window out of its group.

| Argument | Value | Description |
| --- | --- | --- |
| `windowId` | string | The ID, or `active` for the window with the focus. |

Result: object. The window.

| Field | Value | Description |
| --- | --- | --- |
| `windowId` | string | Its ID. |

| Error | Meaning |
| --- | --- |
| `NO_WINDOW` | There is no such window. |
| `WRONG_MODE` | The screen does not scroll, or the user turned scrolling off. |
| `REFUSED` | The engine did not do it. The detail has a `reason` where the engine gives one. |

While the session is locked, the call fails.

#### strip.changed

```text
plasmazonesctl subscribe strip.changed
```

A strip can have changed, or the screen starts or stops to scroll. New pixel sizes alone, of a column or of the screen, can come with no event.

| Argument | Value | Description |
| --- | --- | --- |
| `change` | object | `screen` is the ID of the screen. |

This is an event. With `--initial`, the state comes from `strip.get`.

## Exit codes

| Code | Meaning |
| --- | --- |
| `0` | Success, also when a function returns false. |
| `1` | An error from the server, or another failure. Also a connection that ended after the call went out. |
| `2` | Wrong usage. |
| `3` | No connection. The call did not go out. |
| `4` | No answer in time. The call can still run. |

## Environment

| Variable | Meaning |
| --- | --- |
| `PLASMAZONES_SOCKET` | The path of the socket of the daemon. The daemon and `plasmazonesctl` both read it. |
| `PHOSPHOR_PLACEMENT_SOCKET` | The path of the socket when `PLASMAZONES_SOCKET` is not set. Each program that places the windows uses this one. |
| `XDG_RUNTIME_DIR` | The directory of the socket when no variable gives its path. |
| `WAYLAND_DISPLAY` | A part of the name of the socket, `plasmazones-$WAYLAND_DISPLAY.sock`. Without that socket, `plasmazonesctl` takes `phosphor-placement-$WAYLAND_DISPLAY.sock`. |

## Other targets

The target `bridge` is only for the compositor. This page does not list its functions. `plasmazonesctl schema bridge` prints them.

## Examples

Put the window with the focus into zone 2:

```text
plasmazonesctl placement moveToZone active 2
```

Print the ID of the window with the focus:

```text
plasmazonesctl placement status --field focusedWindow
```

List the tiling algorithms:

```text
plasmazonesctl layouts list algorithm
```

Print each change of the windows, and the current windows first:

```text
plasmazonesctl subscribe placement.windowsChanged --initial
```

## See also

- [D-Bus API and the move from PlasmaZones 3](<DBUS.md>)
