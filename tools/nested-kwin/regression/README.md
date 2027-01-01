<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Nested-KWin regression probes

The probes check placement, tiling, scrolling and effect fixes live, against a real compositor. Each probe sets up
a scene in a new nested KWin session (`../run-nested.sh`, `../daemon.sh`) and asserts the current behavior. Each
probe showed the defect on the old build and not on the build with the fix. The exceptions are the rows that the
table calls a control, a smoke check or a regression row. They guard a fix but do not tell the two builds apart.

## Use

```bash
tools/nested-kwin/regression/run.sh --list                  # the probe table
tools/nested-kwin/regression/run.sh f1151-touch-forgets-claim f1022-new-desktop-move
tools/nested-kwin/regression/run.sh --host phosphor --phosphor-build ../Phosphor/build fcross-host-placement
tools/nested-kwin/regression/run.sh all                     # every probe, a few hours
tools/nested-kwin/regression/run.sh --out DIR --build build-nounity all
```

- `--host kwin` (default, or `PZR_HOST`) runs probes against nested KWin (`../run-nested.sh`, `../daemon.sh`).
  `--host phosphor` runs portable probes against headless Phosphor (`--phosphor-build DIR`, default
  `../Phosphor/build` or `PZR_PHOSPHOR_BUILD`) with its in-process placement engine on a private D-Bus session.
- Each probe gets a new session, on socket `pzregress` and state dir `$XDG_RUNTIME_DIR/pz-regress-nest`. Thus an
  interactive nested session is not touched. `PZR_SETTLE` (default 15 s on KWin, 2 s on Phosphor) is the pause
  between sessions.
- The logs go to `--out DIR` (default `$XDG_RUNTIME_DIR/pz-regression/<date>-<time>`): `NAME.out`, `NAME.kwin.log`,
  `NAME.daemon.log`, `NAME.session.log` and `summary.txt`.

The exit status of run.sh:

| Status | Meaning |
| --- | --- |
| 0 | All probes passed. |
| 1 | A probe failed. |
| 2 | No probe failed, but one or more could not set up their scene. |

## Requirements

- For `--host kwin`, the build tree (`build/bin`, including `plasmazonesd` and `plasmazonesctl`), `qdbus6`, and
  `kscreen-doctor`.
- For `--host phosphor`, a Phosphor build directory containing `bin/phosphor` and `bin/phosphorctl`, plus
  `plasmazonesctl` for placement IPC calls.
- python3 with the GTK4 bindings (PyGObject).
- dbus-python and Pillow, for the probes that capture the output (f110, fdesk-live-*).
- kwriteconfig6, for fdesk-live-kwin-slide.
- PySide6 for `f345-caption-push`, `f1154`, `f1156`, `f1157` (with its xcb platform plugin for `f1157`), `f1182`, `fengine-float-reopen`, `f1333` and `fstack-minimums-fit`.
- Spectacle for `f136-capture-overlay-scroll` and `f136-capture-overlay-snap`.
- Xwayland for flag X.
- Flag F probes use `fakeinput/`. run.sh builds it into `<build>/regression-fakeinput` (Qt6 Gui and KWayland).
- Flag T probes use `twinoutputs/`. run.sh builds it into `<build>/regression-twinoutputs` (Qt6 Gui). It copies
  `kwin_wayland` into the `bin/` directory there. The loader ignores `LD_PRELOAD` for the installed binary, which has
  a file capability. The copy has none, so the nested compositor runs without realtime priority.
- Flag U probes use `untiledclient/`. run.sh builds it into `<build>/regression-untiledclient` (a C compiler,
  wayland-client, wayland-protocols and wayland-scanner).

## Probe names and flags

The number in a probe name is the audit finding that the probe came from (F1151). For the later probes, it is the
issue that the probe covers (#1151, #1153, #1155). Thus two probes can have the same number.
f1151-touch-forgets-claim is audit finding F1151, and f1151-scroll-visit-back-to-zone is issue #1151. A probe named
with f and a word (fdrag, ffocus, fresize, fscale, fsplash) has the name of the behavior that it covers.

The flags in the tables:

| Flag | Meaning |
| --- | --- |
| X | Xwayland |
| N | The permission checks of KWin are off. Requires `--host kwin`. |
| F | The fakeinput tool (includes N). Requires `--host kwin`. |
| T | Every `Virtual-*` output reports the manufacturer TST and the model Twin, as two monitors of one model do. Requires `--host kwin`. |
| U | The untiledclient test client |
| S | Each output is 1600x900. |
| W | Each output is 5120x1440 (32:9). |
| K | Keep the state home of the previous probe (`after=NAME` runs NAME first). |

A `kenv=KEY=VALUE` in a row goes into the environment of the nested compositor, where the effect reads it (for
example, the thumbnail trace switch). A plain `KEY=VALUE` goes into the environment of the probe.

## Results

A probe ends with `RESULT: PASS`, `RESULT: FAIL` or `RESULT: STAGING-FAILED`, and exits with 0, 1 or 2.

- STAGING-FAILED means that the scene did not hold (a window did not map, a race did not occur, the KWin scripting
  flake). The verdict does not count. Run the probe again. After a failed check, such a probe ends as a FAIL.
- A dead nested daemon at the end is a FAIL.
- Some probes depend on timing (f1013, f1147, f1149, f625-rules-burst-refetch). By design, their scene setup fails
  from time to time.

## Write a probe

1. Copy `probes/f1022-new-desktop-move.sh`. It has the SPDX header and a comment with Runner, Staging and Asserts.
   It then has `NEST="$1"`, `LOG="$2"` and `. "$(dirname "$0")/../lib.sh"`.
2. Set up the scene with the lib helpers.
3. Gate the scene setup with `stage_fail`.
4. Assert with `check DESC ACTUAL OP WANT`.
5. End with `finish`.
6. Add a row to `TABLE` in run.sh.

`lib.sh` documents each helper. Signal the daemon only through its gated pid, never by name. The gated pid
(`dpid`) is the `SO_PEERCRED` peer of the nested placement IPC socket (`plasmazones-$WAYLAND_DISPLAY.sock`). It must
have comm `plasmazonesd` and a `dbus-run-session` bus in its environment.

`run.sh` starts the nested daemon with `daemon.sh` so its log goes to `daemon.log`. `lib.sh` talks to the daemon
through `plasmazonesctl` on the nested placement socket, with host socket environment variables stripped. `lib.sh`
fails the scene setup of a probe if the socket peer is not the daemon that `daemon.sh` started. `finish` fails a
probe if its daemon died or was replaced.

## Probes

| Probe | Outputs, flags | Asserts |
|---|---|---|
| f71-strip-counter-own-move | 2, XS | an X11 strip tile moved by `move_window_right` is never countered as an external move |
| f105-split-keeps-desktop-zones | 1 | splitting a monitor into virtual screens re-files memberships; a two-desktop window keeps its zone on both through split and un-split |
| f110-vertical-move-direction | 1, NS | `move_window_up` and `move_window_down` between stacked zones animate in the direction of the move (a regression row) |
| f138-session-layout-switch | 1 | with "Layout switches: This session only", a `next_layout` switch is gone after a daemon restart; in Remember mode it stays |
| f138-session-mode-toggle | 1 | with "Layout switches: This session only", a `toggle_autotile` mode change is gone after a daemon restart; in Remember mode it stays |
| f138-session-selector-drop | 1, F | with "Layout switches: This session only", a layout picked by a drop on the drag zone selector is gone after a daemon restart; in Remember mode it stays |
| f138-desktop-getters-activity | 1 | `assignments.resolve` reports a mode toggle on the current activity, saved and for the session only |
| f160-rule-after-daemon-move | 2, N | a monitor-scoped hide-title-bar rule applies right after a daemon move onto that monitor and lets go on the move back |
| f161-move-to-screen-redesk | 2, N | with per-output desktops, a daemon move onto another monitor re-desks the window onto the desktop that monitor shows |
| f181-picker-toggle | 1 | the layout picker shortcut toggles the picker: 10 fast presses alternate open and close, and a press after Escape opens it again |
| f209-hidden-tiling-returns / -monitors, f209-hidden-strip-returns / -snapped-view | 1 (2 for monitors) | tiling or scrolling goes off and on while its desktop is out of view, and then has the windows of that desktop again. While it is off, they are in a zone and at a free position. The layout in view (on the same monitor, or on the other one) stays |
| f209-hidden-tiling-assigned, f209-hidden-strip-assigned (each also -snapped-view) | 1 | the same, when the desktop out of view gets a snapping layout and then its mode again |
| f209-hidden-mode-change / -tiled-view / -scrolled-view | 1 | a desktop out of view goes from tiling to scrolling and back. Each time, the new mode has its windows, at its places |
| f209-sticky-third-desktop | 1 | a window on all desktops has a place on a tiling desktop and in the strip of another one. It has both again after scrolling goes off and on and a third desktop is shown first |
| f209-sticky-snapped-desktop / -scroll / -more | 1 | a window on all desktops has its free size on a desktop that snaps, and its place again on the desktop that tiles or scrolls. In -more it is not the only window there |
| f209-sticky-strip-returns / -tiled-view / -other-switch | 1 (2 for other-switch) | scrolling goes off and on while a snapping desktop, or a tiling one, is in view. The strip of the hidden desktop then has its window on all desktops again, at the size of its column. A desktop switch on the other monitor before that moves no window |
| f310-overflow-float-half | 1, S | an overflow window floated back into vs:1 is announced there, counted on vs:1 only, keeps its free frame, and Meta+F tiles it on vs:1 |
| f345-caption-push | 1 | caption changes reach the registry (changed back while the daemon was down, first change to ""), and a Title rule follows retitles with no focus change |
| f379-tile-move-rule-verdict | 2, S | noBorder follows each landing of a tile moved between two bsp monitors |
| f488-tiled-not-snapped | 1, F | once the monitor goes autotile the isSnapped and zone rules stop matching a formerly snapped window, and FFM does not activate it |
| f552-copied-layout-zone-ids | 1, S | a copied or imported layout gets fresh zone ids, once, and a quick-layout round trip lands in the right zone |
| f573-no-dbus-errors-daemon-gone | 2, F | a drag across two monitors with the daemon gone logs no placement transport failure lines |
| f589-leg-ends-at-grab | 1, FS | a move grab, a resize grab or a maximize ends a running placement leg |
| f593-tiling-float-refloat | 1, F | float, drag-insert unfloat, float again: two float signals, the window ends unmaximized and active |
| f622-drag-redesk-held | 2, F | with per-output desktops, no desktop-membership carry during a drag onto another monitor; the free drop has no zone |
| f622-drag-desktop-switch | 1, F | control: a free drop after a mid-drag desktop switch lands on the new desktop with no zone |
| f625-restore-cache-refetch | 2, F | the effect refetches pending restores once per layout switch, desktop switch, setting change and output move, and reopened apps are not teleported |
| f625-rules-burst-refetch | 1 | ten rule edits in a burst refetch rules and pending restores once |
| f639-floating-evacuee-unplug | 2 | a floating evacuee never reads not-floating through the unplug, lands floating with no zone, and returns floating |
| f648-stash-forgets-departed | 2 | a strip window that left and came back gets the default width; sticky and multi-desktop windows keep theirs; a new window of the app is not given the departed one's |
| f653-cross-screen-leg-rule | 2 | a daemon move onto another monitor takes the placeIn timing from the rule scoped to the destination |
| f670-snap-float-evacuee | 2 | a snap float whose monitor goes away stays floating with no zone, returns floating, and the float shortcut still manages it |
| f677-plain-drop-floats-autotile | 2, F | a plain drag of a snapped window onto an autotile monitor floats there at its pre-snap size and leaves the tiles alone until Meta+F |
| f678-bus-float-engine | 2 | the bus setWindowFloating floats and unfloats through the owning engine (bsp and snap) and refuses a phantom id |
| f680-refused-maximize-counter | 1, X | a fixed-size X11 strip tile whose maximize KWin refuses stays unmaximized and is still countered back to its column |
| f685-evacuee-monocle-unmaximize | 2 | a returned Monocle evacuee un-maximized by the user floats and the next retile leaves it unmaximized |
| f699-tab-color-query | 1 | omitted from `all`. `Tiling.scrollTabColors` is compositor-only on 4.0 placement IPC with no public query |
| f702-x11-alt-release-grab | 1, XF | releasing Alt mid-drag on X11 keeps the pointer inside the window's frame |
| f703-restore-cache-setting | 1 | with restore-on-login off the effect caches no pending restores and a reopened app is not put back in its zone |
| f713-drag-onto-tiling-floats | 2, F | dragging a snapped or free window onto a bsp monitor leaves its tiles alone mid-drag; the drop floats, Meta+F tiles |
| f718-arrival-move-back-x11 / -wayland | 2 XFS / 2 FS | a script move back off the autotile monitor after a daemon arrival is seen as a transfer and the remaining tile fills the monitor |
| f731-drag-between-tiling-monitors | 2, F | a tile dragged between bsp monitors is released from the old engine before it floats on the new one, with tiles untouched mid-drag |
| f736-virtual-screen-drag-tracked | 1, FS | after a drag onto vs:1, a script move back is a transfer and vs:1 drops the window |
| f738-strip-move-to-screen | 2, XF | KWin's Move to Screen of a Wayland and an X11 strip tile is a real crossing and transfer with no counter; scrolling causes none |
| f739-restart-keeps-records | 1 | window records survive a daemon restart and the bring-up sends sticky ahead of each window's metadata |
| f751-crossing-after-move-end | 2, F | with the daemon frozen through the drag's tail, the screen crossing is reported at the move's end, not before |
| f752-keyboard-move-leaves-zone | 1, F | a keyboard move accepted with Return leaves the zone at the free size; Escape puts the window back in its zone |
| f763-registry-follows-removal | 1 | removing a desktop below a snapped window renumbers its record; no release, its zone and frame kept on every switch |
| f763-snap-tile-follow-desktops | 1, S | snap zones and autotile tiles follow a desktop insert, swap and removal |
| f773-verbs-skip-dragged | 1, F | shortcuts and bus verbs leave a window being dragged alone |
| f780-hidden-float-back | 1, S | a float-back kept for a hidden window is re-stated once on first showing and a hand-moved window is left alone |
| f786-desktop-removal-renumber | 1 | removing a desktop renumbers per-desktop assignments, disabled-desktop settings and rules |
| f787-strips-follow-desktops | 1 | per-desktop strips follow a desktop insert, reorder and removal with no release |
| f787-stashed-strip-follows-insert | 1 | a stashed strip and its per-desktop assignment follow a front insert and rebuild when scrolling returns |
| f794-scroll-ffm | 1, FS | smoke check: scrolling focus-follows-mouse focuses the hovered column when on, and does nothing when off |
| f798-desktop-renumber-cache | 1 | after a desktop removal, switching to the renumbered desktop still reaches the daemon |
| f800-removed-desktop-retile | 1 | removing the desktop in view keeps its tiles tracked and tiled |
| f809-removal-while-down | 1 | desktops removed while the daemon is down are renumbered at its next start |
| f811-autotile-drag-return | 2, F | a drag off the autotile monitor and back is seen returning and floats there |
| f814-spots-follow-output | 2, S | floating spots follow an output that moves, and session.json stores them relative to the output |
| f814-login-relative-spot | 2, SFK | a login with the outputs rearranged restores the spot relative to its output (runs after f814-spots-follow-output) |
| f814-v1-migration-rescale | 2, S | the v1 to v2 session migration drops a gone monitor's spot; a rescaled output pulls the spot back onto it |
| f815-output-move-no-reassert | 2, XS | swapping output positions does not counter or reassert strip windows to the old origin |
| f884-drop-beats-late-restore | 1, F | a window dropped before its late restore reply stays where it was dropped |
| f884-reopen-restores-zone | 1, F | control: a reopen that nothing drags still restores into its zone |
| f911-min-size-rereported | 1, XS | an X11 client's grown minimum size is reported again after minimize and a float round trip, and it fits its column |
| f923-keep-above-frame | 1, FS | a kept-above window's moves reach the daemon and it floats back where it was moved |
| f963-minimized-reslot | 1, S | a layout switch re-slots minimized windows' pre-float zones; a window with no matching zone unminimizes floating |
| f973-strip-fullscreen-maximize | 1, X | strip fullscreen and maximize assert no fullscreen area, show no off-position frame and cause no counter |
| f989-strip-maximize-legs | 1, X | maximize and restore of a strip tile animate from the column (placeIn) and from the maximized frame (placeOut), Wayland and X11 |
| f991-late-tileable-adopt | 1 | clearing keep-above tiles the window without stealing focus; a minimized one is left alone |
| f1009-move-inside-settle | 3 | a Move to Screen inside the output settle is the user's move (verdict 4) and stays |
| f1011-monocle-arrival-unmaximize-wayland / -x11 | 2 / 2 X | a column-maximized arrival un-maximized on a Monocle monitor stays there, floating |
| f1012-disable-rule-renumber | 1 | minted disable-rule names follow a desktop removal; user-renamed rules keep their names |
| f1013-superseded-restore-ack | 2 | a stale ack of a superseded restore is not read as a user un-maximize; both Monocle members stay maximized |
| f1014-escape-monocle-drag | 1, F | an Escape-canceled Monocle drag goes back into the stack, maximized and not floating |
| f1015-cancelled-drag-retile-monocle / -bsp / -scroll | 1, F | a canceled engine drag retiles (or reapplies the strip rect) once and restores the tiled look; drops and pre-floated windows do not |
| f1017-parked-snap-gates-disabled / -control | 2 | a parked snap zone is not re-seated into a context disabled while away; the control re-seats it |
| f1018-carry-not-user-snap | 1 | a KWin desktop carry does not count as the user's last-used zone |
| f1022-new-desktop-move | 1 | a desktop created and entered in one KWin call is in range at once |
| f1028-parked-strip-float-inview / -hidden | 2 | a parked scrolling float returns floating at its spot, in and out of view, and the strip comes back whole |
| f1029-parked-overflow-float | 2 | a parked overflow float returns as overflow and tiles when the cap is raised |
| f1030-parked-ratio-returns | 2 | a master-stack context returned out of view keeps its tuned ratio |
| f1032-parked-script-bag | 2, F | aligned-grid tiles come back at their resized frames after the monitor returns |
| f1035-deleted-layout-minimized | 1 | a minimized window of a deleted layout unminimizes into the replacement layout's zone |
| f1041-cancelled-cross-drag | 2, F | a cross-monitor keyboard move KWin cancels keeps its zone and is not released |
| f1042-autotile-off-no-resnap | 1 | switching tiling off with nothing tiled resnaps nothing |
| f1046-minimized-evacuee-tile / -snap | 2 | a minimized tile readopted after its monitor returns unfloats into its tile; a minimized snap float evacuee is stated floating at the settle |
| f1048-bus-float-context | 1 | the bus setWindowFloating refuses a hidden-desktop window and a disabled context |
| f1056-stale-ack-move | 1 | a configure superseded by a same-size move is re-issued |
| f1057-vmax-split-move | 1, F | a vertically maximized window moved across a split monitor reports the half it is on |
| f1058-cancelled-suspended-tile | 2, F | a keyboard-canceled drag of a tile suspended over a snapping monitor is retiled |
| f1060-restatement-keeps-maximize | 1 | a free-spot restatement keeps a maximize made at open |
| f1064-axis-fullscreen-restore-rect | 1 | axis maximize and fullscreen record the restore rect |
| f1071-grab-released-daemon-gone | 1, F | the drag grab is released when the daemon stops mid-drag |
| f1072-edge-maximize-not-cancel | 2, F | an edge maximize on another output is not a cancel |
| f1078-fullscreen-monocle-leaves | 1 | a fullscreen Monocle member moved to a snapping desktop gives its size back |
| f1092-desktop-rule-renumber | 1 | a desktop-only rule is switched off, not deleted, when its desktop goes; a later rule renumbers |
| f1093-context-layout-delete | 1 | deleting a context-assigned layout floats its windows back to their spots |
| f1097-hidden-strip-order | 2, F | an out-of-view strip comes back whole and in order after one evacuee is touched |
| f1099-hidden-return-seats-tiles | 2 | autotile windows returned out of view are seated and tile when shown; the parked float is kept |
| f1101-desktop-names-relay | 1 | desktop creates and renames are relayed as virtualDesktopNamesChanged |
| f1102-park-mode-switched-scroll / -tile | 2 | a parked context whose desktop was switched to snapping gets no re-seat back |
| f1105-hidden-evacuee-mode-tile / -snap | 2 | an evacuee on a hidden desktop floats in that desktop's own mode |
| f1108-bus-float-hidden-refused | 1 | a foreign setWindowFloatingForScreen on a hidden-desktop window is refused; the effect's own float is not |
| f1112-drag-off-removed-output-snap / -autotile | 2, F | regression rows: a drag held while its output goes away makes no screen-change call at the drop |
| f1114-fullscreen-no-float-back-plain / -fixed | 1 | a strip tile's fullscreen pushes no float-back |
| f1121-background-float-not-announced | 2 | a float on another desktop is not broadcast as floating while the window is a tile in view |
| f1122-tiling-off-snap-float | 2 | an evacuee on a hidden desktop assigned tiling while tiling is off is stated a snap float |
| f1123-bus-float-other-screen | 2 | a foreign setWindowFloatingForScreen naming another monitor is refused |
| f1129-held-drag-unanswered-drop | 3, F | a drag held across an output removal and dropped unanswered settles from where it was held |
| f1130-stale-unsnap-reaches-fallback | 1 | a closed window's unsnap notice reaches the same-app survivor its snap notice reached |
| f1134-hidden-float-lens | 2 | a snap float stated on a hidden tiling desktop with tiling off reads floating |
| f1137-parked-running-mode-snap / -tile | 2 | a parked snap zone is re-seated where the desktop runs snapping; parked tiles are not seated into disabled tiling |
| f1138-float-toggle-screen-hint | 2 | Snap.toggleFloatForWindow naming a monitor the window is not on is refused |
| f1139-readopt-keeps-claim | 2 | an evacuee's Monocle claim survives the park drop inside a Readopt and is taken back at the re-seat |
| f1140-stale-zone-notice-clear / -write | 1 | a stale id's zone notices neither clear nor overwrite the live window's own zone |
| f1141-parked-tab-offscreen | 1, S | on KWin 6.8 a hidden tab stays parked wholly below the output across tab switches, though each switch's acked configure clamps it back on screen |
| f1147-arrival-minimize-float | 2 | a minimized tile whose monitor leaves and returns gets its minimize-float back and tiles |
| f1149-overlapping-settle-reports | 4 | with two settle reports in flight, the second one's park drop waits for its own verdict |
| f1151-touch-forgets-claim | 2 | a touch after a Readopt that left a granted place forgets the Monocle claim, and the next batch does not take it back |
| f1151-scroll-visit-back-to-zone | 1 | a window on every desktop, snapped on a snapping desktop, goes back into its zone after a visit to a scrolling desktop |
| f1153-cropped-straddler-move | 2, S | regression row: KWin's Move to Screen of a scrolling column cropped at its output's edge still hands it to the neighbor's strip under the tracked-output test |
| f1154-straddle-peek | 1, S | a column parked on the memory of an earlier, wider answer while it straddles the screen edge peeks again once its window takes the park, after output scale 1.25 narrows the column below that memory |
| f1155-compositor-only-gate | 1 | the compositor-only IPC bridge admits the KWin effect across a daemon restart, which keeps the strip as it was, and refuses another caller with ACCESS_DENIED |
| f1156-cross-floor | 1, S | a Wayland window that makes itself taller than its share of a two-tile column keeps that height and the tile under it gives way; one too tall to fit beside that tile floats and the tile takes the column back |
| f1157-x11-column-answer / -scaled | 1, XS | an X11 window that keeps resizing itself wider than its column is put back once, then learned, and its column widens to it; the -scaled row runs at output scale 1.25 and fails, saying so, when the frame never reads settled through rounding alone (F337) |
| f1170-shell-unmaps-after-drag | 1, F | the daemon's overlay shell, mapped while a snapping drag holds the trigger, is unmapped again 3 s after the drop |
| f1170-cheatsheet-focus-fsp | 1 | with focus-stealing prevention at Extreme, the cheatsheet's shell becomes the active window when its show maps the shell, and nothing stays mapped after it closes |
| f1393-repeated-activation | 2 | after many fast overlay shows and hides (also a show during a hide and a hide during a show), layout cycles and cheatsheet toggles, the overlay is hidden, no daemon window is mapped, and the daemon's VRAM grew by less than 8 MiB (#1393) |
| f1182-user-maximize-borderless | 1 | with KWin's borderless maximized windows on, a tile the user maximizes stays maximized at the maximize area through the re-tile its decoration change causes, its restore lands back at the tile, and a monocle maximize still reports the minimum without the title bar |
| f1196-split-schemes | 1, W | on a 32:9 screen a lone tiled window takes the 16:9 single-window shape, centered, and Binary Split's Alternate split direction puts four windows in two columns and two rows (#1196) |
| f1266-strip-fullscreen-keeps-column | 1 | a strip tile that goes fullscreen keeps its column, so the other columns keep their frames while it covers the output and after it leaves fullscreen (#1266) |
| f1301-resume-strip-returns | 2 | a scrolling strip whose monitor is dropped and returns, the shape of a sleep that drops the connection, comes back whole: no window floats, the order holds, and each window is back at its frame, the focused one in view (#1301) |
| f163-hidden-snap-returns | 2 | a window snapped on a desktop out of view, whose monitor is dropped and returns, comes back snapped when its desktop is shown: in its zone rect and with its title bar still hidden (PlasmaZones#163) |
| f163-hidden-snap-tiled-view | 2 | the same return while the desktop in view on that monitor tiles: the snapped window on the hidden desktop still comes back snapped when its desktop is shown (PlasmaZones#163) |
| f163-hidden-snap-scrolled-view | 2 | the same, with a scrolling desktop in view (PlasmaZones#163) |
| f163-hidden-snap-per-output | 2 | the tiled-view return with per-output desktops, where the output that holds the windows while their own output is away shows their desktop (PlasmaZones#163) |
| f1313-desktop-move-follows | 1 | a move shortcut that takes a snapped window past the last zone to the next desktop also takes the view there, and the window keeps the focus (#1313) |
| f1381-snapped-on-second-output | 2, S | staging for the two rows below: two apps snapped on Virtual-1 are saved in session.json |
| f1381-login-autostart | 2, SK | in the login phase, two apps that KWin opens on Virtual-0 are restored to their snapped records on Virtual-1 (#1381) |
| f1381-no-login-phase | 2, SK | control: with no login phase, the same two apps stay floating on Virtual-0 |
| f1333-tile-self-resize | 1, S | a tiled Wayland window that resizes itself after it takes its tile, as Zen Browser does at launch, is put back in its tile once (#1333) |
| f1435-float-toggle-title-bar | 1 | with Hide title bars on, a window that the float shortcut floats and puts back, one press at a time and in bursts of presses 0.15 s to 0.6 s apart, has its title bar exactly while it floats, in snapping, autotile and scrolling (#1435) |
| fkeep-placement-snap / -tile / -scroll | 1, US (snap: UFS) | a window that a keepPlacement rule matches goes back to its zone, tile or column when it resizes itself or maximizes itself, and a window without the rule keeps the default of its mode. Snap: the lock stops after 6 put-backs, and a user resize stays (#1378) |
| fkeep-placement-restart / -resnap | 1, US | the lock still holds a snapped window after a daemon restart, and after a scale change it holds the window in the resnapped zone (#1378) |
| frules-vocabulary | 1 | regression row: the snapToZone, exclude, setOsdEnabled and lockContext rules take effect after each process registers the rule vocabulary at its start |
| funtiled-nudge-snap / -supersede / -minimized / -tile / -scroll / -fixed | 1, US | a Wayland client that ignores a configure without a tiled state, as winewayland.drv does, fills its zone, tile or column. The KWin tile of the nudge goes after a newer command, a minimized window gets the nudge when it shows, and a fixed-size client gets no nudge (#1378) |
| fpip-recenter | 1, US | a scrolling column whose client answers each configure with its own 16:9 frame, a pixel wider than the column, stays centered through 6 focus moves (Firefox Picture-in-Picture). With smart gaps on, it ends centered in its new column after the other columns close |
| fdrag-float-keeps-size | 1, FS | with column width and window height on "Window decides", a resized floating window drag-inserted into the strip with the trigger held is a column at its size on both axes (the drop indicator, the popup drop and the adopted arm are not staged) |
| fstack-minimums-fit | 1, FS | a drop on the middle of a column whose stack cannot hold the minimum heights of both windows opens a column of its own, and the dropped window stays on the output |
| fsplash-sibling-size-scroll / -tile / -snap | 1, S | a splash under the minimum window size that closes before its app's main window opens does not hand the main window its frame: on scrolling and tiling it is a column or a tile, on snapping it opens at its own size |
| fengine-float-reopen | 1, S | a window that the scrolling engine floated (the column beside a stacked tile cannot hold it) closes floating. The next window of its app takes a column, not the closed window's frame |
| f251-evicted-popout-reopen | 1 | a window that a title rule evicts from autotile right after it opens, and that then closes, does not make the next window of its app open floating. The new window tiles |
| fresize-centred-edge | 1, FS | with Center the focused column set to Always, two Meta+right drags of a lone column's left edge each make the column twice the drag wider, centered. With Center short columns on, a drag of the bottom edge up keeps the height that the drag released, centered across. A drag of the top edge down does the same (#1478) |
| fresize-symmetric-live / -scaled | 1, FS | with Center the focused column set to Always, a lone column is centered. A Meta+right drag of one of its edges moves the other edge by the same distance while the button is held. The client gets the width, and nothing moves at the release. A drag past the screen edge stops at the work area. With Center the focused column set to Never, the left edge stays. The -scaled row runs at output scale 1.25 |
| fresize-neighbors-follow | 1, FS | three columns, and a Meta+right drag of the right edge of the middle one. While the button is held, the column after it is painted as far from its frame as the edge moved. The column before it moves with the left edge, which moves under Center the focused column set to Always. Neither committed frame changes during the drag. In 8 captures over about 2 s after the release, each column is still painted there. After the release settles, and after Escape, each column is painted at its frame |
| fresize-release-settle / -plain / -x11 | 1, FS (-x11: FSX) | with Center the focused column set to Always and the motion curve spring:12.00,0.80, a Meta+right drag of the right edge of the middle of three columns. fresize-release-settle has the strip-jelly pack on the scroll, and -plain has none. After the release of the symmetric resize, each column edge on three lines of pixels stays where it was painted during the hold, in every capture for 1.5 s. -x11 (a regression row) opens the columns on Xwayland, which keeps the one-edge resize: the strip centers the column after the release, and each edge moves one way only |
| fresize-then-width-verbs | 1, FS | after a Meta+right drag widens one of two columns and pushes the other part way past the edge, equalize puts the widened one back at the even split and brings the other back inside the output; the scrolling reset doing the same is the control |
| fmaximize-tile | 1 | a user maximize of a tile on a tiling screen is the tile engine's maximize to edges: the tile fills the maximize area, the other tiles stay, the maximize survives a retile, and the restore puts it back at a tile (workspace#28) |
| fmaximize-snap | 1 | regression row: a user maximize of a snapped window is KWin's maximize, the window keeps its zone while maximized, and the restore puts it back at the zone rect (workspace#28) |
| fown-fullscreen-snap / -tile / -scroll | 1 | with the FullscreenOwnWorkspace option on, a window that goes fullscreen moves to a new workspace that the monitor then shows, comes back to its frame when it leaves fullscreen while the emptied workspace goes, and a close there shows the origin with the window last active there focused (#1201) |
| fold-content-per-event | 1 | a maximize takes the old content from before the resize when its pack samples it, also after a restore or another window with a different pack. A pack without old content captures nothing, and an unused snapshot is released (workspace#316) |
| fown-maximize-snap / -tile / -scroll | 1 | with the MaximizedOwnWorkspace option on, a window the user maximizes moves to a new workspace, stays maximized there and covers the output, with no un-maximize on the way. Its restore brings it back to its frame between the windows it was between, where the compositor finds the window that the return activates (#1201). In -snap, the window is snapped to zone 2 first. On its own workspace, which snaps too, the snap state must keep no zone for it, and a resnap must leave it maximized. Its restore must bring it back into zone 2 (PlasmaZones#143) |
| fown-maximize-scroll-slow | 1 | fown-maximize-scroll with the daemon frozen for 1.5 s after it opens the own workspace, so the client answers the move before the strip there maximizes the window again: the window must stay maximized through the move (PlasmaZones#105) |
| fown-restart-snap / -tile / -scroll | 1 | an own workspace survives a daemon restart: the maximized window stays on it, maximized, and its restore after the restart brings it back to its place (#1201) |
| fown-maximize-scroll-desktop | 1 | fown-maximize-scroll with the reporter's setup: only the origin desktop scrolls, snapping and tiling are off, and new desktops get no default layout. The window is active before the maximize. The own workspace does not tile. The window must stay maximized there, cover the output and not come back at once (PlasmaZones#137) |
| fown-maximize-scroll-desktop-snap / -layout | 1 | fown-maximize-scroll-desktop with an own workspace that snaps: snapping is on with the default layout on new desktops (-snap), or only new desktops get the default layout (-layout). The window must get no zone there, stay maximized and cover the output (PlasmaZones#143) |
| fown-maximize-scroll-desktop-tile | 1 | fown-maximize-scroll-desktop with tiling on and every other desktop of the output autotiled, so the own workspace autotiles. The window must stay maximized there, cover the output and not come back at once (PlasmaZones#145) |
| fown-maximize-scroll-desktop-background | 1 | fown-maximize-scroll-desktop with c active when b is maximized, so the strip keeps its view on c and b's maximized frame starts off the output. On the own workspace, which does not tile, b must cover the output (PlasmaZones#144) |
| fown-maximize-tile-desktop / -snap / -scroll | 1 | fown-maximize-scroll-desktop with an origin desktop that autotiles, and an own workspace that runs no placement mode, that snaps (-snap) or that scrolls (-scroll). The window must stay maximized there and cover the output. Its restore must bring it back once, not maximized, with no new own workspace (PlasmaZones#145) |
| fown-maximize-snap-desktop-tile / -scroll | 1 | fown-maximize-scroll-desktop with an origin desktop that snaps, and an own workspace that autotiles (-tile, with tiling on) or scrolls (-scroll). b is snapped to zone 2 and maximized by KWin. The window must stay maximized there and cover the output. Its restore must bring it back once, not maximized and into zone 2, not into the entry zone of the crossing (PlasmaZones#143, PlasmaZones#145) |
| fown-maximize-scroll-center / -scroll-slow-center / -scroll-desktop-center | 1 | the row without `-center`, with the strip set to center the focused column (CenterFocusedColumn always). The window is active before the maximize, and the strip must center it again after its return (PlasmaZones#105, PlasmaZones#137) |
| fown-maximize-scroll-tabs / -scroll-desktop-tabs / -scroll-tabs-background | 1 | fown-maximize-scroll or -scroll-desktop with a, b and c of one app and `Scrolling.Behavior.GroupSameAppAsTabs` on, so they make one tabbed column. b is the shown tab, or with `-background` a hidden tab that maximizes itself. Only b opens an own workspace. The other tabs stay in their column, and b comes back as a column of its own after it. Only `-background` reproduces PlasmaZones#139. The other two check the shown tab |
| f105-own-workspace-strip-focus-fullscreen / -maximize | 1 | a strip window that comes back from its own workspace after fullscreen or a maximize is KWin's active window, the strip's active column and inside the output (PlasmaZones#105) |
| f105-own-workspace-strip-focus-fullscreen-center / -maximize-center | 1 | the row without `-center`, with the strip set to center the focused column (CenterFocusedColumn always). The strip must center s2 again after its return (PlasmaZones#105) |
| fown-borderless | 1 | with the BorderlessOwnWorkspace option on, a window with no title bar that covers the output moves to a new workspace, and comes back when it gets its title bar and frame back (#1201) |
| fown-visitor / -scroll / -maximize / -maximize-scroll | 1 | a window that opens while the monitor shows an own workspace goes to the workspace the owner came from, and its close brings the monitor back to the owner (#1201, kde-fullscreen-spaces#3). The owner is fullscreen, or maximized in the `-maximize` rows. Virtual-0 snaps, or scrolls in the `-scroll` rows |
| fown-open-maximized-snap / -tile / -scroll | 1 | with the MaximizedOwnWorkspace option on, a window that maps maximized gets its own workspace at once, stays maximized there and covers the output. In the tile and scroll rows, the engine of the own workspace must not adopt it as a plain tile or column, which ends the maximize and closes the own workspace (#1201) |
| fown-tab-join | 1 | with the MaximizedOwnWorkspace option and tab grouping on, a window b of the same app as the maximized scrolling column of a opens in a column of its own, and a stays maximized. No own workspace opens or closes, and the desktop count does not change. A FAIL reproduces the loop in which b, a tab of the maximized column, goes to a new workspace, comes back at once, and adds a desktop on each pass until KWin's limit |
| fown-origin-removed | 1 | a maximized window b has its own workspace T, and its origin empties. Dynamic workspaces remove the origin, and KWin renumbers T. b keeps T, its maximize and its strip column. A new window d opens on T in a column beside b, and the restore of b leaves both in the strip |
| f136-capture-overlay-scroll / -snap | 1, F | Needs Spectacle. Every own-workspace option is on. The premade rule refuses the Spectacle region selector an own workspace. While the selector is up and after the recording starts, the monitor stays on its workspace, and a click on a window reaches it. On a scrolling screen, a click on a tab pill activates its tab while the input-transparent recording frame covers every desktop (PlasmaZones#136) |
| fclaim-release-PATH-MODE | 1 (2 for output) | each release path of the maximize-to-edges claim (PATH float, snap, flip, desktop, fullscreen, output; MODE tile or scroll) leaves KWin's maximize bit where the engine has the window, and the next maximize and restore move both together (workspace#28) |
| fmaximize-daemon-restart-tile / -scroll / -monocle | 1 | a window an engine maximized (a tile or a column maximized to the edges, or a monocle stack) keeps its maximize while the daemon is down and after it returns, with no un-maximize on the way, and a user restore after the restart still restores it |
| fscale-fixed-device-pixels | 1, S | at scale 1.25, a layout whose fixed zones count device pixels snaps a window to the zone divided by the scale; the same zones counted in logical pixels are the control |
| fstrip-epoch-seed | 1 | an effect that loads while the daemon runs reads the strip epochs at bring-up, and its first desktop switch retires strip state |
| ffocus-covered-raise | 1, S | with the Focused animation set to play only for covered windows, swapping focus between windows that do not overlap starts no focus animation. Raising a window over one that covers it starts one on the window that gets the focus, in either order of the focus change and the raise. A window that is uncovered while another one keeps the focus starts none, and a window whose dialog stays above it gets the animation in place of the dialog. In the revealed mode that animation gets the reveal mask, and a pack that reads `iCoverCount` gets the covers, which a capture shows in the right place. A restore from minimized with its raise at once, a desktop switch, swaps between snapped windows and a window that opens on top start none. A raise a second after the restore starts one. The same rule holds in an autotiling monocle stack (each focus change starts one), between bsp tiles and between scrolling columns (none), and for a column raised over a floating window (one, with the reveal mask at revealed). An effect that loads while no window has the focus starts none at the load. The daemon refuses an unknown mode. Its control shows each swap starting one in the always mode |
| fdesk-return-parked | 1, S | a parked strip column stays wholly below the output while its desktop is out of view and when the desktop comes back, over four switches |
| fdesk-live-slide / -dissolve / -crosszoom / -cube | 1, FS | during a desktop switch with that pack, the cursor is drawn where the pointer is, and the windows of both desktops keep changing on the screen. Nothing jumps at the end of the switch or moves after it, and after the switch the cursor is still drawn |
| fdesk-live-retarget | 1, FS | a second switch during a slide switch continues from what is on the screen: the first desktop does not go away at once |
| fdesk-live-return | 1, FS | a switch back to the first desktop during a slide switch continues from what is on the screen, and the first desktop, now current again, is not drawn black on the outgoing side |
| fdesk-live-scroll | 1, FS | a slide switch to a scrolling desktop with strip-jelly and the curve spring:12,0.8: the strip slides in live, nothing jumps when the switch ends, and the strip does not move after it |
| fdesk-live-scroll-use | 1, FS | as fdesk-live-scroll, and a column of the new strip is activated during the switch: the strip scrolls to it during the switch, not after it |
| fdesk-live-kwin-slide | 1, FS | control: with no pack, KWin's own Slide keeps the cursor and the windows of both desktops moving |
| fdaemon-exit-parked | 1, S | when the daemon exits, a parked strip column comes back on the output at its free frame, and every window lies inside the output. After a restart, the strip parks those columns again |
| ftab-close-parked | 1, S | when the shown tab of a two-tab column closes, the hidden tab comes into its column from its park, not from the bottom edge of the output |
| ftab-join-parked | 1, S | a new window that joins a parked column as a tab leaves the old window of the column at its park, and the close of the new tab brings the hidden tab in from there |
| fchord-button-held | 1, F | a mouse button used as the modifier of the strip's wheel chord (Back) does not reach the window while a chord uses it. A plain click or drag of it does. A click whose motion and release come in one batch leaves the button up, and so does a press whose release a window move consumes. A later wheel turn then does not scroll the strip (#181) |
| fchord-button-pill | 1, F | a tab indicator does not take the pointer while a mouse button is down. A Back chord across the indicator reaches no window. A left drag that ends on it reaches the window as a press and a release. With the chord on the left button and the right button down, a left click on a tab shows that tab (#181) |
| fcross-host-placement | 2 | checks layout assignment, autotile tiling, float toggling, zone snapping and workspace switching on both KWin and Phosphor |
| fgroup-center-always | 1, S | linking two columns under Always centering centers the group bounding box and reports matching positive `link` ids in `stripModelJson` |
| fgroup-focus-noscroll | 1, S | switching focus between linked group members under Always centering keeps `viewOffsetPx` and window frames unchanged |
| fgroup-drop-side | 1, FS | dropping into a column's inner side band links on horizontal and vertical strips, while dropping into the outer edge band creates a standalone column |
| fgroup-resize-centered | 1, FS | interactively resizing a member of a centered linked group keeps the group centered and its neighbor adjacent |
| fgroup-restore | 1, S | linked column groups survive a daemon restart and re-adoption |
| foverflow-move-autotile | 2, S | autotile overflow moves open windows to the next screen or desktop, floats in place when full or on cap drop, and follows desktop moves only when enabled |
| foverflow-move-snapping | 2, S | snapping overflow moves open windows only with auto-assign enabled, snaps on the destination screen or desktop, and follows desktop moves only when enabled |

## Follow-up probes

The header of each follow-up probe also tells what main (8ca183308) prints instead. Thus a run on the two builds
shows the change.

| Probe | Outputs, flags | Asserts |
|---|---|---|
| fu-optout-inview-evacuee | 2 | a snap float evacuated onto an in-view autotile:none desktop reads not floating, still not once that desktop switches to snapping, and floats again when its monitor returns |
| fu-optout-hidden-evacuee | 2 | an evacuee whose own desktop on the landing monitor is a hidden opt-out is not stated a float there, and reads not floating once shown and once that desktop switches to snapping |
| fu-optout-cross-screen-move | 2 | a floating window (snapped first, or never snapped) moved onto the opt-out by KWin lands not floating and is a free window back home |
| fu-optout-plain-drop | 2, F | a window dragged onto the opt-out with no trigger, from a snapping or a tiling monitor, lands not floating, and still reads not floating once that desktop switches to snapping |
| fu-optout-desktop-switched | 1 | switching a desktop to the opt-out drops its snap floats (in view at once, hidden when shown) and keeps zone snaps as memory |
| fu-optout-tiling-release-bsp / -scroll | 1 | a window a tiling engine releases into the opt-out does not get its old snap float back |
| fu-optout-float-verbs | 2 | the float and restore shortcuts, setWindowFloating and toggleFloatForWindow do nothing on the opt-out (a second output runs bsp, so the opt-out gate decides, not the engine-disabled one) |
| fu-optout-minimize | 1 | a minimize of a kept zone snap stores no float on the opt-out |
| fu-optout-restart | 1 | a float the opt-out dropped is not restored by a daemon restart |
| fu-optout2-drag-overlay | 2, F | regression row: a snap-trigger drag over the opt-out draws no zone overlay there, and the drop commits no zone |
| fu-optout2-zone-selector | 2, F | the drag zone selector stays hidden on the opt-out and still shows on a snapping screen |
| fu-optout2-snap-release | 1 | a snapping desktop switched to the opt-out announces its snapped windows unsnapped in place, and switching back resnaps them |
| fu-optout2-strip-release | 1 | a scrolling desktop switched to the opt-out leaves every strip window on screen, a free-spot window back at its spot |
| fu-dbusctx-thumbnail-admitted / -keyboard / -pixels | 1, F | the effect's snap-assist thumbnail pushes (dma-buf, or raw pixels) are admitted by the compositor trust gate. The dma-buf rows also check that each accepted buffer imports as a GPU texture, with no fallback to pixels. The keyboard row opens Snap Assist with no overlay drawn first |
| fu-snap-hold-title-bar-snapped / -zone / -always | 1 | a rule that hides the title bar of a snapped window does not end the snap hold, and the free size has the right title bar |
| fu-dbusctx-spoof-refused | 1 | a bridge thumbnail push from a shell process gets `ACCESS_DENIED` |
| fu-dbusctx-settings-errors | 1 | bad `settings` IPC requests get `NO_KEY` or `INVALID_ARG` errors at once |
| fu-dbusctx-drop-proxy-owner | 1, F | a drop proxy is retired when the process that registered it closes its socket connection |
| ftwin-output-rename | 2, T | the id of the other output flips both ways. Its desktops stay autotile, and the desktop out of view keeps its order and master size |

## Limits

- The probes do not set up step 3 of the optout outline. That step checks an internal bridge `screen_changed`
  `WindowStateEntry` with floating false, which is not exposed on public placement IPC. The probe asserts the log
  line and the float state instead.
- `f699-tab-color-query` is omitted from `run.sh all` and fails staging immediately. `Tiling.scrollTabColors` is a
  compositor-only bridge call with no public placement IPC query.
- Part A of dbusctx (the kwin_wayland_wrapper of the Plasma session, and a KWin restart under it) needs the host
  session. It is not a nested probe.
