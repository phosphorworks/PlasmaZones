#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# run.sh: run placement regression probes, each in a fresh nested session.
#
# Usage:
#   tools/nested-kwin/regression/run.sh [--host kwin|phosphor] [--out DIR] [--build DIR]
#                                       [--phosphor-build DIR] PROBE... | all
#   tools/nested-kwin/regression/run.sh --list
#
#   --host HOST           compositor host: kwin (default, or PZR_HOST) or phosphor
#   --out DIR             where the logs go (default $XDG_RUNTIME_DIR/pz-regression/<date>-<time>)
#   --build DIR           the configure dir under test, relative to the repo root (default build, or
#                         PZ_NESTED_BUILD)
#   --phosphor-build DIR  Phosphor build dir with bin/phosphor and bin/phosphorctl (default
#                         PZR_PHOSPHOR_BUILD or ../Phosphor/build)
#   --list                print the probe table and exit
#
# Per probe, DIR gets NAME.out (the probe's output, ending in its RESULT line), NAME.kwin.log
# (the compositor), NAME.daemon.log (plus NAME.daemon-earlier.log when the probe restarted the
# daemon) and NAME.session.log (the harness). summary.txt holds the table printed at the end.
# Exit status: 0 every probe passed, 1 a probe failed, 2 none failed but one or more could not
# stage.
#
# The sessions run on their own socket and state dir (PZ_NESTED_SOCKET, default pzregress, and
# PZ_NESTED_DIR, default $XDG_RUNTIME_DIR/pz-regress-nest), so an interactive nested session on
# the default socket is left alone. PZR_SETTLE (seconds, default 15 on KWin and 2 on Phosphor) is
# the pause between one session's end and the next one's start.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"

# NAME SCRIPT OUTPUTS FLAGS [after=NAME] [kenv=KEY=VALUE ...] [KEY=VALUE ...]
# FLAGS: X Xwayland, N KWin's permission checks off, F the fakeinput tool (implies N), U the
# untiledclient test client, T every Virtual-* output reports one manufacturer and model (the
# twinoutputs library), S every output 1600x900, W every output 5120x1440 (32:9), K keep the previous probe's state home (with after=NAME, which run.sh runs
# immediately before), - none. kenv=KEY=VALUE goes into the nested compositor's environment
# (the effect reads it there), a plain KEY=VALUE into the probe's.
TABLE='
f71-strip-counter-own-move f71-strip-counter-own-move.sh 2 XS
f105-split-keeps-desktop-zones f105-split-keeps-desktop-zones.sh 1 -
f110-vertical-move-direction f110-vertical-move-direction.sh 1 NS
f138-session-layout-switch f138-session-layout-switch.sh 1 -
f138-session-mode-toggle f138-session-mode-toggle.sh 1 -
f138-session-selector-drop f138-session-selector-drop.sh 1 F
f138-desktop-getters-activity f138-desktop-getters-activity.sh 1 -
f160-rule-after-daemon-move f160-rule-after-daemon-move.sh 2 N
f161-move-to-screen-redesk f161-move-to-screen-redesk.sh 2 N
f181-picker-toggle f181-picker-toggle.sh 1 -
f209-hidden-tiling-returns f209-hidden-tiling-returns.sh 1 -
f209-hidden-tiling-returns-monitors f209-hidden-tiling-returns.sh 2 -
f209-hidden-strip-returns f209-hidden-tiling-returns.sh 1 - PZ_F209_HIDDEN=scroll
f209-hidden-strip-returns-snapped-view f209-hidden-tiling-returns.sh 1 - PZ_F209_HIDDEN=scroll PZ_F209_SHOWN=snap
f209-hidden-tiling-assigned f209-hidden-tiling-returns.sh 1 - PZ_F209_BY=assign
f209-hidden-tiling-assigned-snapped-view f209-hidden-tiling-returns.sh 1 - PZ_F209_BY=assign PZ_F209_SHOWN=snap
f209-hidden-strip-assigned f209-hidden-tiling-returns.sh 1 - PZ_F209_BY=assign PZ_F209_HIDDEN=scroll
f209-hidden-strip-assigned-snapped-view f209-hidden-tiling-returns.sh 1 - PZ_F209_BY=assign PZ_F209_HIDDEN=scroll PZ_F209_SHOWN=snap
f209-hidden-mode-change f209-hidden-mode-change.sh 1 -
f209-hidden-mode-change-tiled-view f209-hidden-mode-change.sh 1 - PZ_F209_SHOWN=tile
f209-hidden-mode-change-scrolled-view f209-hidden-mode-change.sh 1 - PZ_F209_SHOWN=scroll
f209-sticky-strip-returns f209-sticky-strip-returns.sh 1 -
f209-sticky-third-desktop f209-sticky-third-desktop.sh 1 -
f209-sticky-snapped-desktop f209-sticky-snapped-desktop.sh 1 -
f209-sticky-snapped-desktop-scroll f209-sticky-snapped-desktop.sh 1 - PZ_F209_MODE=scroll
f209-sticky-snapped-desktop-more f209-sticky-snapped-desktop.sh 1 - PZ_F209_MORE=1
f209-sticky-strip-returns-tiled-view f209-sticky-strip-returns.sh 1 - PZ_F209_SHOWN=tile
f209-sticky-strip-returns-other-switch f209-sticky-strip-returns.sh 2 - PZ_F209_SHOWN=tile PZ_F209_OTHER_SWITCH=1
f310-overflow-float-half f310-overflow-float-half.sh 1 S
f345-caption-push f345-caption-push.sh 1 -
f379-tile-move-rule-verdict f379-tile-move-rule-verdict.sh 2 S
f488-tiled-not-snapped f488-tiled-not-snapped.sh 1 F
f552-copied-layout-zone-ids f552-copied-layout-zone-ids.sh 1 S
f573-no-dbus-errors-daemon-gone f573-no-dbus-errors-daemon-gone.sh 2 F
f589-leg-ends-at-grab f589-leg-ends-at-grab.sh 1 FS
f593-tiling-float-refloat f593-tiling-float-refloat.sh 1 F
f622-drag-redesk-held f622-drag-redesk-held.sh 2 F
f622-drag-desktop-switch f622-drag-desktop-switch.sh 1 F
f625-restore-cache-refetch f625-restore-cache-refetch.sh 2 F
f625-rules-burst-refetch f625-rules-burst-refetch.sh 1 -
f639-floating-evacuee-unplug f639-floating-evacuee-unplug.sh 2 -
f648-stash-forgets-departed f648-stash-forgets-departed.sh 2 -
f653-cross-screen-leg-rule f653-cross-screen-leg-rule.sh 2 -
f670-snap-float-evacuee f670-snap-float-evacuee.sh 2 -
f677-plain-drop-floats-autotile f677-plain-drop-floats-autotile.sh 2 F
f678-bus-float-engine f678-bus-float-engine.sh 2 -
f680-refused-maximize-counter f680-refused-maximize-counter.sh 1 X
f685-evacuee-monocle-unmaximize f685-evacuee-monocle-unmaximize.sh 2 -
# f699-tab-color-query is omitted from 'all': Tiling.scrollTabColors is compositor-only on 4.0 placement IPC with no public read.
# f699-tab-color-query f699-tab-color-query.sh 1 -
f702-x11-alt-release-grab f702-x11-alt-release-grab.sh 1 XF
f703-restore-cache-setting f703-restore-cache-setting.sh 1 -
f713-drag-onto-tiling-floats f713-drag-onto-tiling-floats.sh 2 F
f718-arrival-move-back-x11 f718-arrival-move-back.sh 2 XFS PZR_F718_CLIENT=x11
f718-arrival-move-back-wayland f718-arrival-move-back.sh 2 FS PZR_F718_CLIENT=wayland
f731-drag-between-tiling-monitors f731-drag-between-tiling-monitors.sh 2 F
f736-virtual-screen-drag-tracked f736-virtual-screen-drag-tracked.sh 1 FS
f738-strip-move-to-screen f738-strip-move-to-screen.sh 2 XF
f739-restart-keeps-records f739-restart-keeps-records.sh 1 -
f751-crossing-after-move-end f751-crossing-after-move-end.sh 2 F
f752-keyboard-move-leaves-zone f752-keyboard-move-leaves-zone.sh 1 F
f763-registry-follows-removal f763-registry-follows-removal.sh 1 -
f763-snap-tile-follow-desktops f763-snap-tile-follow-desktops.sh 1 S
f773-verbs-skip-dragged f773-verbs-skip-dragged.sh 1 F
f780-hidden-float-back f780-hidden-float-back.sh 1 S
f786-desktop-removal-renumber f786-desktop-removal-renumber.sh 1 -
f787-strips-follow-desktops f787-strips-follow-desktops.sh 1 -
f787-stashed-strip-follows-insert f787-stashed-strip-follows-insert.sh 1 -
f794-scroll-ffm f794-scroll-ffm.sh 1 FS
f1387-electron-plain f1387-electron-scroll.sh 1 S PZR_EMODE=plain
f1387-electron-deferred f1387-electron-scroll.sh 1 S PZR_EMODE=deferred
f1387-electron-maximized f1387-electron-scroll.sh 1 S PZR_EMODE=maximized
f1387-electron-splash f1387-electron-scroll.sh 1 S PZR_EMODE=splash
f1387-electron-krule0 f1387-electron-scroll.sh 1 S PZR_EMODE=plain PZR_KRULE=0
f1387-electron-krule3 f1387-electron-scroll.sh 1 S PZR_EMODE=plain PZR_KRULE=3
f1387-race-pre f1387-login-race.sh 1 S PZR_RACE=pre
f1387-race-post0 f1387-login-race.sh 1 S PZR_RACE=post PZR_DELAY=0
f798-desktop-renumber-cache f798-desktop-renumber-cache.sh 1 -
f800-removed-desktop-retile f800-removed-desktop-retile.sh 1 -
f809-removal-while-down f809-removal-while-down.sh 1 -
f811-autotile-drag-return f811-autotile-drag-return.sh 2 F
f814-spots-follow-output f814-spots-follow-output.sh 2 S
f814-login-relative-spot f814-login-relative-spot.sh 2 SFK after=f814-spots-follow-output
f814-v1-migration-rescale f814-v1-migration-rescale.sh 2 S
f815-output-move-no-reassert f815-output-move-no-reassert.sh 2 XS
f884-drop-beats-late-restore f884-drop-beats-late-restore.sh 1 F
f884-reopen-restores-zone f884-reopen-restores-zone.sh 1 F
f911-min-size-rereported f911-min-size-rereported.sh 1 XS
f923-keep-above-frame f923-keep-above-frame.sh 1 FS
f963-minimized-reslot f963-minimized-reslot.sh 1 S
f973-strip-fullscreen-maximize f973-strip-fullscreen-maximize.sh 1 X
f989-strip-maximize-legs f989-strip-maximize-legs.sh 1 X
f991-late-tileable-adopt f991-late-tileable-adopt.sh 1 -
f1009-move-inside-settle f1009-move-inside-settle.sh 3 -
f1011-monocle-arrival-unmaximize-wayland f1011-monocle-arrival-unmaximize.sh 2 -
f1011-monocle-arrival-unmaximize-x11 f1011-monocle-arrival-unmaximize.sh 2 X PZ_F1011_CLIENT=x11
f1012-disable-rule-renumber f1012-disable-rule-renumber.sh 1 -
f1013-superseded-restore-ack f1013-superseded-restore-ack.sh 2 -
f1014-escape-monocle-drag f1014-escape-monocle-drag.sh 1 F
f1015-cancelled-drag-retile-monocle f1015-cancelled-drag-retile.sh 1 F PZ_F1015_RUN=monocle
f1015-cancelled-drag-retile-bsp f1015-cancelled-drag-retile.sh 1 F PZ_F1015_RUN=bsp
f1015-cancelled-drag-retile-scroll f1015-cancelled-drag-retile.sh 1 F PZ_F1015_RUN=scroll
f1017-parked-snap-gates-disabled f1017-parked-snap-gates.sh 2 - PZ_F1017_RUN=disabled
f1017-parked-snap-gates-control f1017-parked-snap-gates.sh 2 - PZ_F1017_RUN=control
f1018-carry-not-user-snap f1018-carry-not-user-snap.sh 1 -
f1022-new-desktop-move f1022-new-desktop-move.sh 1 -
f1028-parked-strip-float-inview f1028-parked-strip-float.sh 2 - PZ_F1028_RUN=inview
f1028-parked-strip-float-hidden f1028-parked-strip-float.sh 2 - PZ_F1028_RUN=hidden
f1029-parked-overflow-float f1029-parked-overflow-float.sh 2 -
f1030-parked-ratio-returns f1030-parked-ratio-returns.sh 2 -
f1032-parked-script-bag f1032-parked-script-bag.sh 2 F
f1035-deleted-layout-minimized f1035-deleted-layout-minimized.sh 1 -
f1041-cancelled-cross-drag f1041-cancelled-cross-drag.sh 2 F
f1042-autotile-off-no-resnap f1042-autotile-off-no-resnap.sh 1 -
f1046-minimized-evacuee-tile f1046-minimized-evacuee.sh 2 - PZ_F1046_RUN=tile
f1046-minimized-evacuee-snap f1046-minimized-evacuee.sh 2 - PZ_F1046_RUN=snap
f1048-bus-float-context f1048-bus-float-context.sh 1 -
f1056-stale-ack-move f1056-stale-ack-move.sh 1 -
f1057-vmax-split-move f1057-vmax-split-move.sh 1 F
f1058-cancelled-suspended-tile f1058-cancelled-suspended-tile.sh 2 F
f1060-restatement-keeps-maximize f1060-restatement-keeps-maximize.sh 1 -
f1064-axis-fullscreen-restore-rect f1064-axis-fullscreen-restore-rect.sh 1 -
f1071-grab-released-daemon-gone f1071-grab-released-daemon-gone.sh 1 F
f1072-edge-maximize-not-cancel f1072-edge-maximize-not-cancel.sh 2 F
f1078-fullscreen-monocle-leaves f1078-fullscreen-monocle-leaves.sh 1 -
f1092-desktop-rule-renumber f1092-desktop-rule-renumber.sh 1 -
f1093-context-layout-delete f1093-context-layout-delete.sh 1 -
f1097-hidden-strip-order f1097-hidden-strip-order.sh 2 F
f1099-hidden-return-seats-tiles f1099-hidden-return-seats-tiles.sh 2 -
f1101-desktop-names-relay f1101-desktop-names-relay.sh 1 -
f1102-park-mode-switched-scroll f1102-park-mode-switched.sh 2 - PZ_F1102_RUN=scroll
f1102-park-mode-switched-tile f1102-park-mode-switched.sh 2 - PZ_F1102_RUN=tile
f1105-hidden-evacuee-mode-tile f1105-hidden-evacuee-mode.sh 2 - PZ_F1105_RUN=tile
f1105-hidden-evacuee-mode-snap f1105-hidden-evacuee-mode.sh 2 - PZ_F1105_RUN=snap
f1108-bus-float-hidden-refused f1108-bus-float-hidden-refused.sh 1 -
f1112-drag-off-removed-output-snap f1112-drag-off-removed-output.sh 2 F PZ_F1112_B=snap
f1112-drag-off-removed-output-autotile f1112-drag-off-removed-output.sh 2 F PZ_F1112_B=autotile
f1114-fullscreen-no-float-back-plain f1114-fullscreen-no-float-back.sh 1 - PZ_F1114_CLIENT=plain
f1114-fullscreen-no-float-back-fixed f1114-fullscreen-no-float-back.sh 1 - PZ_F1114_CLIENT=fixed
f1121-background-float-not-announced f1121-background-float-not-announced.sh 2 -
f1122-tiling-off-snap-float f1122-tiling-off-snap-float.sh 2 -
f1123-bus-float-other-screen f1123-bus-float-other-screen.sh 2 -
f1129-held-drag-unanswered-drop f1129-held-drag-unanswered-drop.sh 3 F
f1130-stale-unsnap-reaches-fallback f1130-stale-unsnap-reaches-fallback.sh 1 -
f1134-hidden-float-lens f1134-hidden-float-lens.sh 2 -
f1137-parked-running-mode-snap f1137-parked-running-mode.sh 2 - PZ_F1137_RUN=snap
f1137-parked-running-mode-tile f1137-parked-running-mode.sh 2 - PZ_F1137_RUN=tile
f1138-float-toggle-screen-hint f1138-float-toggle-screen-hint.sh 2 -
f1139-readopt-keeps-claim f1139-readopt-keeps-claim.sh 2 -
f1140-stale-zone-notice-clear f1140-stale-zone-notice.sh 1 - PZ_F1140_RUN=a
f1140-stale-zone-notice-write f1140-stale-zone-notice.sh 1 - PZ_F1140_RUN=d
f1141-parked-tab-offscreen f1141-parked-tab-offscreen.sh 1 S
f1147-arrival-minimize-float f1147-arrival-minimize-float.sh 2 -
f1149-overlapping-settle-reports f1149-overlapping-settle-reports.sh 4 -
f1151-touch-forgets-claim f1151-touch-forgets-claim.sh 2 -
f1151-scroll-visit-back-to-zone f1151-scroll-visit-back-to-zone.sh 1 -
f1153-cropped-straddler-move f1153-cropped-straddler-move.sh 2 S
f1154-straddle-peek f1154-straddle-peek.sh 2 S
f1155-compositor-only-gate f1155-compositor-only-gate.sh 1 -
f1156-cross-floor f1156-cross-floor.sh 1 S
f1157-x11-column-answer f1157-x11-column-answer.sh 1 XS
f1157-x11-column-answer-scaled f1157-x11-column-answer.sh 1 XS PZ_F1157_SCALE=1.25
f1170-shell-unmaps-after-drag f1170-shell-unmaps-after-drag.sh 1 F
f1170-cheatsheet-focus-fsp f1170-cheatsheet-focus-fsp.sh 1 -
f1393-repeated-activation f1393-repeated-activation.sh 2 -
f1182-user-maximize-borderless f1182-user-maximize-borderless.sh 1 -
f1196-split-schemes f1196-split-schemes.sh 1 W
f1333-tile-self-resize f1333-tile-self-resize.sh 1 S
fkeep-placement-snap fkeep-placement.sh 1 UFS PZ_FKEEP_MODE=snap
fkeep-placement-tile fkeep-placement.sh 1 US PZ_FKEEP_MODE=tile
fkeep-placement-scroll fkeep-placement.sh 1 US PZ_FKEEP_MODE=scroll
fkeep-placement-restart fkeep-placement.sh 1 US PZ_FKEEP_MODE=restart
fkeep-placement-resnap fkeep-placement.sh 1 US PZ_FKEEP_MODE=resnap
frules-vocabulary frules-vocabulary.sh 1 -
funtiled-nudge-snap funtiled-nudge.sh 1 US PZ_FNUDGE_MODE=snap
funtiled-nudge-supersede funtiled-nudge.sh 1 US PZ_FNUDGE_MODE=supersede
funtiled-nudge-minimized funtiled-nudge.sh 1 US PZ_FNUDGE_MODE=minimized
funtiled-nudge-tile funtiled-nudge.sh 1 US PZ_FNUDGE_MODE=tile
funtiled-nudge-scroll funtiled-nudge.sh 1 US PZ_FNUDGE_MODE=scroll
funtiled-nudge-fixed funtiled-nudge.sh 1 US PZ_FNUDGE_MODE=fixed
fpip-recenter fpip-recenter.sh 1 US
fmaximize-tile fmaximize-tile.sh 1 -
fmaximize-snap fmaximize-snap.sh 1 -
fchord-button-held fchord-button-held.sh 1 F
fchord-button-pill fchord-button-pill.sh 1 F
fmaximize-daemon-restart-tile fmaximize-daemon-restart.sh 1 - PZ_FOWN_MODE=tile
fmaximize-daemon-restart-scroll fmaximize-daemon-restart.sh 1 - PZ_FOWN_MODE=scroll
fmaximize-daemon-restart-monocle fmaximize-daemon-restart.sh 1 - PZ_FOWN_MODE=monocle
fown-fullscreen-snap fown-fullscreen.sh 1 - PZ_FOWN_MODE=snap
fown-fullscreen-tile fown-fullscreen.sh 1 - PZ_FOWN_MODE=tile
fown-fullscreen-scroll fown-fullscreen.sh 1 - PZ_FOWN_MODE=scroll
fown-maximize-snap fown-maximize.sh 1 - PZ_FOWN_MODE=snap
fown-maximize-tile fown-maximize.sh 1 - PZ_FOWN_MODE=tile
fown-maximize-scroll fown-maximize.sh 1 - PZ_FOWN_MODE=scroll
fown-maximize-scroll-slow fown-maximize.sh 1 - PZ_FOWN_MODE=scroll PZ_FOWN_SLOW_DAEMON=1
fown-maximize-scroll-desktop fown-maximize.sh 1 - PZ_FOWN_MODE=scroll-desktop
fown-maximize-scroll-center fown-maximize.sh 1 - PZ_FOWN_MODE=scroll PZ_FOWN_CENTER=1
fown-maximize-scroll-slow-center fown-maximize.sh 1 - PZ_FOWN_MODE=scroll PZ_FOWN_SLOW_DAEMON=1 PZ_FOWN_CENTER=1
fown-maximize-scroll-desktop-center fown-maximize.sh 1 - PZ_FOWN_MODE=scroll-desktop PZ_FOWN_CENTER=1
fown-maximize-scroll-tabs fown-maximize.sh 1 - PZ_FOWN_MODE=scroll PZ_FOWN_TABS=1
fown-maximize-scroll-desktop-tabs fown-maximize.sh 1 - PZ_FOWN_MODE=scroll-desktop PZ_FOWN_TABS=1
fown-maximize-scroll-tabs-background fown-maximize.sh 1 - PZ_FOWN_MODE=scroll PZ_FOWN_TABS=2
fown-maximize-scroll-desktop-snap fown-maximize.sh 1 - PZ_FOWN_MODE=scroll-desktop PZ_FOWN_DEST=snap
fown-maximize-scroll-desktop-layout fown-maximize.sh 1 - PZ_FOWN_MODE=scroll-desktop PZ_FOWN_DEST=layout
fown-maximize-scroll-desktop-tile fown-maximize.sh 1 - PZ_FOWN_MODE=scroll-desktop PZ_FOWN_DEST=tile
fown-maximize-scroll-desktop-background fown-maximize.sh 1 - PZ_FOWN_MODE=scroll-desktop PZ_FOWN_BACKGROUND=1
fown-maximize-scroll-float fown-maximize.sh 1 - PZ_FOWN_MODE=scroll PZ_FOWN_FLOAT=1
fown-maximize-tile-float fown-maximize.sh 1 - PZ_FOWN_MODE=tile PZ_FOWN_FLOAT=1
fown-maximize-tile-desktop fown-maximize.sh 1 - PZ_FOWN_MODE=tile-desktop
fown-maximize-tile-desktop-snap fown-maximize.sh 1 - PZ_FOWN_MODE=tile-desktop PZ_FOWN_DEST=snap
fown-maximize-tile-desktop-scroll fown-maximize.sh 1 - PZ_FOWN_MODE=tile-desktop PZ_FOWN_DEST=scroll
fown-maximize-snap-desktop-tile fown-maximize.sh 1 - PZ_FOWN_MODE=snap-desktop PZ_FOWN_DEST=tile
fown-maximize-snap-desktop-scroll fown-maximize.sh 1 - PZ_FOWN_MODE=snap-desktop PZ_FOWN_DEST=scroll
fown-restart-snap fown-restart.sh 1 - PZ_FOWN_MODE=snap
fown-borderless fown-borderless.sh 1 -
fclaim-release-float-tile fclaim-release.sh 1 - PZ_CLAIM_PATH=float PZ_FOWN_MODE=tile
fclaim-release-float-scroll fclaim-release.sh 1 - PZ_CLAIM_PATH=float PZ_FOWN_MODE=scroll
fclaim-release-snap-tile fclaim-release.sh 1 - PZ_CLAIM_PATH=snap PZ_FOWN_MODE=tile
fclaim-release-snap-scroll fclaim-release.sh 1 - PZ_CLAIM_PATH=snap PZ_FOWN_MODE=scroll
fclaim-release-flip-tile fclaim-release.sh 1 - PZ_CLAIM_PATH=flip PZ_FOWN_MODE=tile
fclaim-release-flip-scroll fclaim-release.sh 1 - PZ_CLAIM_PATH=flip PZ_FOWN_MODE=scroll
fclaim-release-desktop-tile fclaim-release.sh 1 - PZ_CLAIM_PATH=desktop PZ_FOWN_MODE=tile
fclaim-release-desktop-scroll fclaim-release.sh 1 - PZ_CLAIM_PATH=desktop PZ_FOWN_MODE=scroll
fclaim-release-fullscreen-tile fclaim-release.sh 1 - PZ_CLAIM_PATH=fullscreen PZ_FOWN_MODE=tile
fclaim-release-fullscreen-scroll fclaim-release.sh 1 - PZ_CLAIM_PATH=fullscreen PZ_FOWN_MODE=scroll
fclaim-release-output-tile fclaim-release.sh 2 - PZ_CLAIM_PATH=output PZ_FOWN_MODE=tile
fclaim-release-output-scroll fclaim-release.sh 2 - PZ_CLAIM_PATH=output PZ_FOWN_MODE=scroll
fown-visitor fown-visitor.sh 1 -
fown-visitor-scroll fown-visitor.sh 1 - PZ_FOWN_MODE=scroll
fown-visitor-maximize fown-visitor.sh 1 - PZ_FOWN_STATE=maximize
fown-visitor-maximize-scroll fown-visitor.sh 1 - PZ_FOWN_STATE=maximize PZ_FOWN_MODE=scroll
fown-open-maximized-snap fown-open-maximized.sh 1 - PZ_FOWN_MODE=snap
fown-open-maximized-tile fown-open-maximized.sh 1 - PZ_FOWN_MODE=tile
fown-open-maximized-scroll fown-open-maximized.sh 1 - PZ_FOWN_MODE=scroll
fown-tab-join fown-tab-join.sh 1 -
fown-origin-removed fown-origin-removed.sh 1 -
fown-restart-tile fown-restart.sh 1 - PZ_FOWN_MODE=tile
fown-restart-scroll fown-restart.sh 1 - PZ_FOWN_MODE=scroll
f136-capture-overlay-scroll f136-capture-overlay-input.sh 1 F PZ_F136_MODE=scroll
f136-capture-overlay-snap f136-capture-overlay-input.sh 1 F PZ_F136_MODE=snap
f1266-strip-fullscreen-keeps-column f1266-strip-fullscreen-keeps-column.sh 1 -
f105-own-workspace-strip-focus-fullscreen f105-own-workspace-strip-focus.sh 1 - PZ_FOWN_MODE=fullscreen
f105-own-workspace-strip-focus-maximize f105-own-workspace-strip-focus.sh 1 - PZ_FOWN_MODE=maximize
f105-own-workspace-strip-focus-fullscreen-center f105-own-workspace-strip-focus.sh 1 - PZ_FOWN_MODE=fullscreen PZ_FOWN_CENTER=1
f105-own-workspace-strip-focus-maximize-center f105-own-workspace-strip-focus.sh 1 - PZ_FOWN_MODE=maximize PZ_FOWN_CENTER=1
fown-return-laid-out-maximize fown-return-laid-out.sh 1 - PZ_FOWN_MODE=maximize
fown-return-laid-out-fullscreen fown-return-laid-out.sh 1 - PZ_FOWN_MODE=fullscreen
f1301-resume-strip-returns f1301-resume-strip-returns.sh 2 -
f163-hidden-snap-returns f163-hidden-snap-returns.sh 2 -
f163-hidden-snap-tiled-view f163-hidden-snap-returns.sh 2 - PZ_F163_VIEW=tile
f163-hidden-snap-scrolled-view f163-hidden-snap-returns.sh 2 - PZ_F163_VIEW=scroll
f163-hidden-snap-per-output f163-hidden-snap-returns.sh 2 - PZ_F163_VIEW=tile PZ_F163_PER_OUTPUT=1
f1313-desktop-move-follows f1313-desktop-move-follows.sh 1 -
f1381-snapped-on-second-output f1381-snapped-on-second-output.sh 2 S
f1381-login-autostart f1381-login-autostart.sh 2 SK after=f1381-snapped-on-second-output PZR_LOGIN=1
f1381-no-login-phase f1381-login-autostart.sh 2 SK after=f1381-snapped-on-second-output PZR_LOGIN=0
f1375-free-edge f1375-free-edge.sh 1 S
f1375-free-edge-clamp f1375-free-edge.sh 1 S PZR_CROP=false
f1435-float-toggle-title-bar f1435-float-toggle-title-bar.sh 1 -
fdrag-float-keeps-size fdrag-float-keeps-size.sh 1 FS
fstack-minimums-fit fstack-minimums-fit.sh 1 FS
frestore-floated-size-gate frestore-floated-size-gate.sh 1 -
fsplash-sibling-size-scroll fsplash-sibling-size.sh 1 S PZ_FSPLASH_MODE=scroll
fsplash-sibling-size-tile fsplash-sibling-size.sh 1 S PZ_FSPLASH_MODE=tile
fsplash-sibling-size-snap fsplash-sibling-size.sh 1 S PZ_FSPLASH_MODE=snap
fengine-float-reopen fengine-float-reopen.sh 1 S
f251-evicted-popout-reopen f251-evicted-popout-reopen.sh 1 -
fresize-centred-edge fresize-centred-edge.sh 1 FS
fresize-symmetric-live fresize-symmetric-live.sh 1 FS
fresize-symmetric-live-scaled fresize-symmetric-live.sh 1 FS PZ_SYMRESIZE_SCALE=1.25
fresize-neighbors-follow fresize-neighbors-follow.sh 1 FS
fresize-release-settle fresize-release-settle.sh 1 FS PZ_SETTLE_JELLY=1
fresize-release-settle-plain fresize-release-settle.sh 1 FS
fresize-release-settle-x11 fresize-release-settle.sh 1 FSX PZ_SETTLE_CLIENT=x11
fresize-then-width-verbs fresize-then-width-verbs.sh 1 FS
fscale-fixed-device-pixels fscale-fixed-device-pixels.sh 1 S
fstrip-epoch-seed fstrip-epoch-seed.sh 1 -
ffocus-covered-raise ffocus-covered-raise.sh 1 S
fdesk-return-parked fdesk-return-parked.sh 1 S
fdesk-live-slide fdesk-live-switch.sh 1 FS PZ_FDESK_PACK=desktop-slide
fdesk-live-dissolve fdesk-live-switch.sh 1 FS PZ_FDESK_PACK=desktop-dissolve
fdesk-live-crosszoom fdesk-live-switch.sh 1 FS PZ_FDESK_PACK=desktop-crosszoom
fdesk-live-cube fdesk-live-switch.sh 1 FS PZ_FDESK_PACK=desktop-cube
fdesk-live-retarget fdesk-live-switch.sh 1 FS PZ_FDESK_PACK=desktop-slide PZ_FDESK_RETARGET=1
fdesk-live-return fdesk-live-switch.sh 1 FS PZ_FDESK_PACK=desktop-slide PZ_FDESK_RETARGET=1 PZ_FDESK_RETARGET_DESK=1
fdesk-live-scroll fdesk-live-switch.sh 1 FS PZ_FDESK_PACK=desktop-slide PZ_FDESK_SCROLL=1
fdesk-live-scroll-use fdesk-live-switch.sh 1 FS PZ_FDESK_PACK=desktop-slide PZ_FDESK_SCROLL=1 PZ_FDESK_ACTIVATE=1
fdesk-live-kwin-slide fdesk-live-switch.sh 1 FS PZ_FDESK_PACK=none
fdaemon-exit-parked fdaemon-exit-parked.sh 1 S
ftab-close-parked ftab-close-parked.sh 1 S
ftab-join-parked ftab-join-parked.sh 1 S
fu-optout-inview-evacuee fu-optout-inview-evacuee.sh 2 -
fu-optout-hidden-evacuee fu-optout-hidden-evacuee.sh 2 -
fu-optout-cross-screen-move fu-optout-cross-screen-move.sh 2 -
fu-optout-plain-drop fu-optout-plain-drop.sh 2 F
fu-optout-desktop-switched fu-optout-desktop-switched.sh 1 -
fu-optout-tiling-release-bsp fu-optout-tiling-release.sh 1 - PZ_FU_RELEASE_FROM=bsp
fu-optout-tiling-release-scroll fu-optout-tiling-release.sh 1 - PZ_FU_RELEASE_FROM=scroll
fu-optout-float-verbs fu-optout-float-verbs.sh 2 -
fu-optout-minimize fu-optout-minimize.sh 1 -
fu-optout-restart fu-optout-restart.sh 1 -
fu-optout2-drag-overlay fu-optout2-drag-overlay.sh 2 F
fu-optout2-zone-selector fu-optout2-zone-selector.sh 2 F
fu-optout2-snap-release fu-optout2-snap-release.sh 1 -
fu-optout2-strip-release fu-optout2-strip-release.sh 1 -
fu-dbusctx-thumbnail-admitted fu-dbusctx-thumbnail-admitted.sh 1 F kenv=PHOSPHOR_THUMBNAIL_TRACE=1
fu-dbusctx-thumbnail-admitted-keyboard fu-dbusctx-thumbnail-admitted.sh 1 F kenv=PHOSPHOR_THUMBNAIL_TRACE=1 ORDER=keyboard
fu-dbusctx-thumbnail-admitted-pixels fu-dbusctx-thumbnail-admitted.sh 1 F kenv=PHOSPHOR_THUMBNAIL_TRACE=1 kenv=PHOSPHOR_DMABUF_THUMBNAILS=0 THUMBNAIL_PATH=pixels
fu-snap-hold-title-bar-snapped fu-snap-hold-title-bar.sh 1 - RULE=snapped
fu-snap-hold-title-bar-zone fu-snap-hold-title-bar.sh 1 - RULE=zone
fu-snap-hold-title-bar-always fu-snap-hold-title-bar.sh 1 - RULE=always
fu-dbusctx-spoof-refused fu-dbusctx-spoof-refused.sh 1 -
fu-dbusctx-settings-errors fu-dbusctx-settings-errors.sh 1 -
fdbus-typed-array-setting fdbus-typed-array-setting.sh 1 -
fu-dbusctx-drop-proxy-owner fu-dbusctx-drop-proxy-owner.sh 1 F
ftwin-output-rename ftwin-output-rename.sh 2 T
fcross-host-placement fcross-host-placement.sh 2 -
fgroup-center-always fgroup-center-always.sh 1 S
fgroup-focus-noscroll fgroup-focus-noscroll.sh 1 S
fgroup-drop-side fgroup-drop-side.sh 1 FS
fgroup-resize-centered fgroup-resize-centered.sh 1 FS
fgroup-restore fgroup-restore.sh 1 S
foverflow-move-autotile foverflow-move-autotile.sh 2 S
foverflow-move-snapping foverflow-move-snapping.sh 2 S
'

usage() { sed -n '7,19p' "$0" | sed 's/^# \{0,1\}//'; }
HOST="${PZR_HOST:-kwin}"
OUT=""
BUILD="${PZ_NESTED_BUILD:-build}"
PHOSPHOR_BUILD="${PZR_PHOSPHOR_BUILD:-$REPO/../Phosphor/build}"
LIST=0
REQ=()
while [ $# -gt 0 ]; do
    case "$1" in
    --host)
        [ $# -ge 2 ] || { usage >&2; exit 64; }
        HOST="$2"
        shift 2
        ;;
    --out)
        [ $# -ge 2 ] || { usage >&2; exit 64; }
        OUT="$2"
        shift 2
        ;;
    --build)
        [ $# -ge 2 ] || { usage >&2; exit 64; }
        BUILD="$2"
        shift 2
        ;;
    --phosphor-build)
        [ $# -ge 2 ] || { usage >&2; exit 64; }
        PHOSPHOR_BUILD="$2"
        shift 2
        ;;
    --list)
        LIST=1
        shift
        ;;
    -h | --help)
        usage
        exit 0
        ;;
    -*)
        echo "unknown option $1" >&2
        usage >&2
        exit 64
        ;;
    *)
        REQ+=("$1")
        shift
        ;;
    esac
done

rows() { printf '%s\n' "$TABLE" | awk 'NF && $1 !~ /^#/'; }
row() { rows | awk -v n="$1" '$1 == n'; }
if [ "$LIST" = 1 ]; then
    rows | awk '{ e = ""; for (i = 5; i <= NF; i++) e = e " " $i; printf "%-44s outputs %s  flags %-4s%s\n", $1, $3, $4, e }'
    exit 0
fi
[ "${#REQ[@]}" -gt 0 ] || { usage >&2; exit 64; }

# The run list: "all" is every row in table order; a probe whose row names after=NAME gets NAME
# run immediately before it.
afterof() { row "$1" | tr ' ' '\n' | sed -n 's/^after=//p'; }
RUN=()
add() {
    local a
    [ -n "$(row "$1")" ] || { echo "unknown probe: $1 (see --list)" >&2; exit 64; }
    a=$(afterof "$1")
    if [ -n "$a" ] && { [ "${#RUN[@]}" = 0 ] || [ "${RUN[-1]}" != "$a" ]; }; then
        add "$a"
    fi
    RUN+=("$1")
}
for r in "${REQ[@]}"; do
    if [ "$r" = all ]; then
        for n in $(rows | awk '{ print $1 }'); do
            add "$n"
        done
    else
        add "$r"
    fi
done

case "$HOST" in
kwin | phosphor) ;;
*)
    echo "unknown host '$HOST' (expected kwin or phosphor)" >&2
    exit 64
    ;;
esac

[ -n "${XDG_RUNTIME_DIR:-}" ] || { echo "XDG_RUNTIME_DIR is unset; the nested session needs it" >&2; exit 1; }
_check_plasmazonesctl() {
    if [ -n "${PLASMAZONESCTL:-}" ]; then
        [ -f "$PLASMAZONESCTL" ] && [ -x "$PLASMAZONESCTL" ] \
            || { echo "PLASMAZONESCTL='$PLASMAZONESCTL' is not an executable file" >&2; exit 1; }
    elif [ -f "$REPO/$BUILD/bin/plasmazonesctl" ] && [ -x "$REPO/$BUILD/bin/plasmazonesctl" ]; then
        :
    elif command -v plasmazonesctl >/dev/null 2>&1; then
        :
    else
        echo "no plasmazonesctl binary at $REPO/$BUILD/bin/plasmazonesctl or on PATH; build plasmazonesctl first" >&2
        exit 1
    fi
}
if [ "$HOST" = kwin ]; then
    [ -d "$REPO/$BUILD/bin" ] || { echo "no build tree at $REPO/$BUILD/bin; build first or pass --build" >&2; exit 1; }
    [ -x "$REPO/$BUILD/bin/plasmazonesd" ] || { echo "no plasmazonesd binary at $REPO/$BUILD/bin/plasmazonesd; build first" >&2; exit 1; }
    _check_plasmazonesctl
else
    case "$PHOSPHOR_BUILD" in
    /*) ;;
    *) PHOSPHOR_BUILD="$PWD/$PHOSPHOR_BUILD" ;;
    esac
    PHOSPHOR_BUILD=$(realpath -m "$PHOSPHOR_BUILD")
    [ -x "$PHOSPHOR_BUILD/bin/phosphor" ] || { echo "no phosphor binary at $PHOSPHOR_BUILD/bin/phosphor; build first or pass --phosphor-build" >&2; exit 1; }
    [ -x "$PHOSPHOR_BUILD/bin/phosphorctl" ] || { echo "no phosphorctl binary at $PHOSPHOR_BUILD/bin/phosphorctl; build first or pass --phosphor-build" >&2; exit 1; }
    _check_plasmazonesctl
fi
[ -n "$OUT" ] || OUT="$XDG_RUNTIME_DIR/pz-regression/$(date +%Y%m%d-%H%M%S)"
mkdir -p "$OUT" || exit 1
SOCKET="${PZ_NESTED_SOCKET:-pzregress}"
case "$SOCKET" in
'' | *[!A-Za-z0-9._-]*)
    echo "refusing: PZ_NESTED_SOCKET must match [A-Za-z0-9._-]+, got '$SOCKET'" >&2
    exit 1
    ;;
esac
NEST="${PZ_NESTED_DIR:-$XDG_RUNTIME_DIR/pz-regress-nest}"
HOST_DISPLAY="${DISPLAY:-}"

kwin_pid() { pgrep -u "$(id -u)" -f "^kwin_wayland .*--socket $SOCKET( |\$)" | head -1; }
phosphor_pid() {
    local p
    p=$(cat "$NEST/phosphor.pid" 2>/dev/null)
    if [ -n "$p" ] && [ -O "/proc/$p" ] && [ "$(cat "/proc/$p/comm" 2>/dev/null)" = "phosphor" ] \
        && tr '\0' ' ' < "/proc/$p/cmdline" 2>/dev/null | grep -qF -- " --socket $SOCKET "; then
        echo "$p"
        return 0
    fi
    pgrep -u "$(id -u)" -x phosphor | while read -r cand; do
        if tr '\0' ' ' < "/proc/$cand/cmdline" 2>/dev/null | grep -qF -- " --socket $SOCKET "; then
            echo "$cand"
            break
        fi
    done
}
compositor_pid() {
    if [ "$HOST" = phosphor ]; then
        phosphor_pid
    else
        kwin_pid
    fi
}
SESSION_PID=""
stop_session() {
    local p
    p=$(compositor_pid)
    [ -n "$p" ] && kill "$p"
    for _ in $(seq 60); do
        if [ -z "$(compositor_pid)" ]; then
            [ -n "$SESSION_PID" ] && wait "$SESSION_PID" 2>/dev/null
            SESSION_PID=""
            return 0
        fi
        sleep 1
    done
    echo "the nested compositor on socket $SOCKET did not exit" >&2
    return 1
}
trap 'stop_session; exit 130' INT TERM

# The fakeinput tool, built once into the build tree when a probe in the run needs it.
FI=""
FI_LOG="$OUT/fakeinput-build.log"
if [ "$HOST" = kwin ]; then
for n in "${RUN[@]}"; do
    case "$(row "$n" | awk '{ print $4 }')" in
    *F*)
        FIB="${PZR_FAKEINPUT_BUILD:-$REPO/$BUILD/regression-fakeinput}"
        echo "building fakeinput into $FIB"
        if { [ -f "$FIB/CMakeCache.txt" ] || cmake -S "$HERE/fakeinput" -B "$FIB" > "$FI_LOG" 2>&1; } \
            && cmake --build "$FIB" >> "$FI_LOG" 2>&1 && [ -x "$FIB/fakeinput" ]; then
            FI="$FIB/fakeinput"
        else
            echo "fakeinput did not build (see $FI_LOG). Probes with flag F do not stage." >&2
        fi
        break
        ;;
    esac
done

# The twinoutputs library, built once into the build tree when a probe in the run needs it. Every
# process of the nested session of a probe with flag T preloads it, and the daemon gets it from
# daemonenv. The installed kwin_wayland has a file capability (cap_sys_nice), and the loader
# ignores LD_PRELOAD for such a binary. A probe with flag T therefore runs a copy of kwin_wayland
# from TWBIN. The copy has no file capability, so the nested compositor runs without realtime
# priority.
TW=""
TWBIN=""
TW_FAIL=""
TW_LOG="$OUT/twinoutputs-build.log"
for n in "${RUN[@]}"; do
    case "$(row "$n" | awk '{ print $4 }')" in
    *T*)
        TWB="${PZR_TWINOUTPUTS_BUILD:-$REPO/$BUILD/regression-twinoutputs}"
        echo "building twinoutputs into $TWB"
        if { [ -f "$TWB/CMakeCache.txt" ] || cmake -S "$HERE/twinoutputs" -B "$TWB" > "$TW_LOG" 2>&1; } \
            && cmake --build "$TWB" >> "$TW_LOG" 2>&1 && [ -f "$TWB/libtwinoutputs.so" ]; then
            TW="$TWB/libtwinoutputs.so"
            TWBIN="$TWB/bin"
            # The copy goes to a temporary file beside the target, and mv moves it over the target.
            # A compositor of another run can still run the old copy, and the kernel refuses to
            # write a running binary (ETXTBSY).
            if ! { mkdir -p "$TWBIN" && TWTMP=$(mktemp "$TWBIN/kwin_wayland.XXXXXX") \
                && cp "$(command -v kwin_wayland)" "$TWTMP" && chmod 755 "$TWTMP" \
                && mv -f "$TWTMP" "$TWBIN/kwin_wayland"; } >> "$TW_LOG" 2>&1; then
                rm -f "${TWTMP:-}"
                TW=""
                TW_FAIL="the copy of kwin_wayland failed"
            fi
        else
            TW_FAIL="twinoutputs did not build"
        fi
        if [ -z "$TW" ]; then
            echo "$TW_FAIL (see $TW_LOG). Probes with flag T do not stage." >&2
        fi
        break
        ;;
    esac
done
fi

# The untiledclient test client, built once into the build tree when a probe in the run needs it.
UC=""
UC_LOG="$OUT/untiledclient-build.log"
for n in "${RUN[@]}"; do
    case "$(row "$n" | awk '{ print $4 }')" in
    *U*)
        UCB="${PZR_UNTILEDCLIENT_BUILD:-$REPO/$BUILD/regression-untiledclient}"
        echo "building untiledclient into $UCB"
        if { [ -f "$UCB/CMakeCache.txt" ] || cmake -S "$HERE/untiledclient" -B "$UCB" > "$UC_LOG" 2>&1; } \
            && cmake --build "$UCB" >> "$UC_LOG" 2>&1 && [ -x "$UCB/untiledclient" ]; then
            UC="$UCB/untiledclient"
        else
            echo "untiledclient did not build (see $UC_LOG). Probes with flag U do not stage." >&2
        fi
        break
        ;;
    esac
done

# launch NAME OUTPUTS FLAGS [KEY=VALUE...]: start the session and its daemon, compositor output
# into NAME.kwin.log; the KEY=VALUE pairs go into the compositor's environment
launch() {
    local name="$1" outputs="$2" flags="$3" up=0 attempt
    shift 3
    local klog="$OUT/$name.kwin.log" slog="$OUT/$name.session.log"
    local envs=(PZ_NESTED_FORCE=1 "PZ_NESTED_BUILD=$BUILD" "PZ_NESTED_DIR=$NEST" "PZ_NESTED_SOCKET=$SOCKET" "$@")
    local size=()
    case "$flags" in *X*) envs+=(PZ_NESTED_XWAYLAND=1) ;; esac
    case "$flags" in *[NF]*) envs+=(KWIN_WAYLAND_NO_PERMISSION_CHECKS=1) ;; esac
    case "$flags" in *K*) envs+=(PZ_NESTED_KEEP_STATE=1) ;; esac
    local daemonenv=()
    case "$flags" in *T*)
        envs+=("LD_PRELOAD=${LD_PRELOAD:+$LD_PRELOAD:}$TW" "PATH=$TWBIN:$PATH")
        # The library loads before the sanitizer runtime of an ASan build. That
        # runtime refuses to start in this order unless verify_asan_link_order is 0.
        daemonenv+=("LD_PRELOAD=${LD_PRELOAD:+$LD_PRELOAD:}$TW" "ASAN_OPTIONS=${ASAN_OPTIONS:+$ASAN_OPTIONS:}verify_asan_link_order=0")
        ;;
    esac
    case "$flags" in *S*) size=(1600 900) ;; esac
    case "$flags" in *W*) size=(5120 1440) ;; esac
    : > "$slog"
    for attempt in $(seq 8); do
        X11_BEFORE=$(ls /tmp/.X11-unix 2>/dev/null | tr '\n' ' ')
        env -u PZ_NESTED_VISIBLE -u PZ_NESTED_XWAYLAND -u PZ_NESTED_KEEP_STATE -u KWIN_WAYLAND_NO_PERMISSION_CHECKS \
            "${envs[@]}" setsid "$REPO/tools/nested-kwin/run-nested.sh" "$outputs" "${size[@]}" \
            > "$klog" 2>&1 < /dev/null &
        SESSION_PID=$!
        for _ in $(seq 60); do
            if grep -q "need snap restore\|Loaded effect\|plasmazones.effect" "$klog" 2>/dev/null; then
                up=1
                break
            fi
            kill -0 "$SESSION_PID" 2>/dev/null || break
            sleep 1
        done
        [ "$up" = 1 ] && break
        echo "launch attempt $attempt did not come up:" >> "$slog"
        head -5 "$klog" >> "$slog"
        stop_session
        sleep 5
    done
    [ "$up" = 1 ] || return 1
    sleep 3
    # Start the build-tree daemon via daemon.sh and verify that our daemon owns the session's
    # placement IPC socket. run-nested.sh shadows any legacy 3.x D-Bus service file with /bin/false,
    # so nothing else can start a competing daemon on the nested session.
    local try ok=0
    for try in 1 2 3; do
        env "${daemonenv[@]}" PZ_NESTED_DIR="$NEST" PZ_NESTED_BUILD="$BUILD" "$REPO/tools/nested-kwin/daemon.sh" \
            >> "$slog" 2>&1
        for _ in $(seq 10); do
            if daemon_is_ours; then
                ok=1
                break
            fi
            sleep 0.5
        done
        [ "$ok" = 1 ] && break
        echo "daemon.sh run $try: placement IPC socket is owned by pid '$(ipc_owner)' (comm '$(cat "/proc/$(ipc_owner)/comm" 2>/dev/null)'), daemon.pid is '$(cat "$NEST/daemon.pid" 2>/dev/null)'" >> "$slog"
    done
    [ "$ok" = 1 ]
}
shell_quote() {
    printf "'%s'" "$(printf '%s' "$1" | sed "s/'/'\\\\''/g")"
}
# launch_phosphor NAME OUTPUTS FLAGS [KEY=VALUE...]: start headless Phosphor on a private session,
# with in-process placement exposed over placement IPC.
launch_phosphor() {
    local name="$1" outputs="$2" flags="$3"
    shift 3
    local klog="$OUT/$name.kwin.log" slog="$OUT/$name.session.log"
    local keep_state=0
    case "$flags" in *K*) keep_state=1 ;; esac
    local w=1920 h=1080
    case "$flags" in *S*) w=1600 h=900 ;; esac
    case "$flags" in *W*) w=5120 h=1440 ;; esac
    local xwayland_flag="--no-xwayland"
    case "$flags" in *X*) xwayland_flag="" ;; esac
    : > "$slog"
    : > "$klog"

    local nest_real
    nest_real=$(realpath -m "$NEST") || { echo "refusing: cannot resolve NEST='$NEST'" >> "$slog"; return 1; }
    case "$nest_real" in
    /*/*) ;;
    *)
        echo "refusing: unsafe NEST='$NEST' (resolved '$nest_real')" >> "$slog"
        return 1
        ;;
    esac
    local protected p_real
    for protected in "$HOME" "$XDG_RUNTIME_DIR" "$REPO" /tmp; do
        [ -n "$protected" ] || continue
        p_real=$(realpath -m "$protected")
        if [ "$nest_real" = "$p_real" ] || [ "${p_real#"$nest_real"/}" != "$p_real" ]; then
            echo "refusing: NEST '$nest_real' is or contains '$p_real'" >> "$slog"
            return 1
        fi
    done
    if [ -L "$NEST" ]; then
        echo "refusing: NEST '$NEST' is a symlink" >> "$slog"
        return 1
    fi
    if [ -e "$NEST" ] && [ ! -O "$NEST" ]; then
        echo "refusing: NEST '$NEST' is not owned by the current user" >> "$slog"
        return 1
    fi
    if [ -e "$XDG_RUNTIME_DIR/$SOCKET.lock" ] && ! flock -n "$XDG_RUNTIME_DIR/$SOCKET.lock" true 2>/dev/null; then
        echo "refusing: another compositor holds lock $XDG_RUNTIME_DIR/$SOCKET.lock" >> "$slog"
        return 1
    fi
    if [ "$keep_state" = 0 ]; then
        rm -rf "$NEST"
    fi
    mkdir -p "$NEST/home/config" "$NEST/home/data" "$NEST/home/cache" "$NEST/home/state" || return 1
    chmod 700 "$NEST" || return 1
    rm -f "$NEST/env.sh" "$NEST/phosphor.pid" "$NEST/daemon.pid" "$NEST/phosphor.sock" "$NEST/idwin.log"

    local engine_libs="" shader_packs=""
    if [ -r "$PHOSPHOR_BUILD/CMakeCache.txt" ]; then
        engine_libs=$(sed -n 's/^phosphor-engine-libs_SOURCE_DIR:[^=]*=//p' "$PHOSPHOR_BUILD/CMakeCache.txt" | head -1)
        shader_packs=$(sed -n 's/^phosphor-shader-packs_SOURCE_DIR:[^=]*=//p' "$PHOSPHOR_BUILD/CMakeCache.txt" | head -1)
    fi
    [ -d "$engine_libs/data" ] || engine_libs=$(python3 "$REPO/tools/pinned_phosphor_libs.py" --engine 2>/dev/null || true)
    [ -d "$shader_packs/packs" ] || shader_packs=$(python3 "$REPO/tools/pinned_shader_packs.py" 2>/dev/null || true)
    if [ ! -d "$engine_libs/data" ]; then
        echo "refusing: cannot locate phosphor-engine-libs data directory (checked '$PHOSPHOR_BUILD/CMakeCache.txt' and pinned_phosphor_libs.py)" >> "$slog"
        return 1
    fi
    local repo_data="$NEST/repo-data"
    rm -rf "$repo_data"
    mkdir -p "$repo_data/phosphor-works/shaders"
    for sub in layouts scrolling-templates algorithms; do
        [ -d "$engine_libs/data/$sub" ] && ln -s "$engine_libs/data/$sub" "$repo_data/phosphor-works/$sub"
    done
    if [ -d "$shader_packs" ]; then
        [ -d "$shader_packs/curves" ] && ln -s "$shader_packs/curves" "$repo_data/phosphor-works/curves"
        [ -d "$shader_packs/packs/surface" ] && ln -s "$shader_packs/packs/surface" "$repo_data/phosphor-works/shaders/surface"
        [ -d "$shader_packs/packs/animation" ] && ln -s "$shader_packs/packs/animation" "$repo_data/phosphor-works/shaders/animations"
        [ -d "$shader_packs/packs/overlay" ] && ln -s "$shader_packs/packs/overlay" "$repo_data/phosphor-works/shaders/overlays"
        [ -d "$shader_packs/packs/pointer" ] && ln -s "$shader_packs/packs/pointer" "$repo_data/phosphor-works/shaders/pointer"
    fi

    # Minimal isolated session bus config with no standard_session_servicedirs so neither
    # system plasmazonesd nor desktop portals/wallets can be D-Bus-activated on the test bus.
    cat > "$NEST/dbus-session.conf" <<'EOF'
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:tmpdir=/tmp</listen>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
EOF

    local xdg_data_dirs="$repo_data:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
    local ipc_sock="$NEST/phosphor.sock"
    local out_args=() i
    for ((i = 0; i < outputs; i++)); do
        out_args+=(--output "${w}x${h}+$((i * w)),0")
    done
    local pcmd=("$PHOSPHOR_BUILD/bin/phosphor" --backend headless --null-rhi --socket "$SOCKET" "${out_args[@]}")
    [ -n "$xwayland_flag" ] && pcmd+=("$xwayland_flag")

    local log_rules="phosphor.*.debug=true;plasmazones.*.debug=true;qt.qpa.wayland.debug=false"
    {
        echo "export WAYLAND_DISPLAY=$(shell_quote "$SOCKET")"
        echo "export PHOSPHOR_SOCKET=$(shell_quote "$ipc_sock")"
        echo "export PZR_HOST='phosphor'"
        echo "export PZR_PHOSPHOR_CTL=$(shell_quote "$PHOSPHOR_BUILD/bin/phosphorctl")"
        echo "export XDG_CONFIG_HOME=$(shell_quote "$NEST/home/config")"
        echo "export XDG_DATA_HOME=$(shell_quote "$NEST/home/data")"
        echo "export XDG_CACHE_HOME=$(shell_quote "$NEST/home/cache")"
        echo "export XDG_STATE_HOME=$(shell_quote "$NEST/home/state")"
        echo "export XDG_DATA_DIRS=$(shell_quote "$xdg_data_dirs")"
        echo "export QT_QPA_PLATFORM=wayland"
        echo "unset QT_WAYLAND_RECONNECT PHOSPHOR_PLACEMENT_SOCKET PLASMAZONES_SOCKET PLASMAZONESD_SOCKET"
        echo "export QT_LOGGING_RULES=$(shell_quote "$log_rules")"
        echo "export QT_FORCE_STDERR_LOGGING=1"
        echo "export PZ_NESTED_DIR=$(shell_quote "$NEST")"
        echo "export PZ_NESTED_REPO=$(shell_quote "$REPO")"
        echo "export PZ_NESTED_BUILD=$(shell_quote "$BUILD")"
    } > "$NEST/env.sh.static"

    local pcmd_quoted="" tok
    for tok in "${pcmd[@]}"; do
        pcmd_quoted="${pcmd_quoted:+$pcmd_quoted }$(shell_quote "$tok")"
    done
    local kenv_args=("$@")
    X11_BEFORE=$(ls /tmp/.X11-unix 2>/dev/null | tr '\n' ' ')
    ln -sf "$klog" "$NEST/daemon.log"
    env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u QT_QPA_PLATFORM -u QT_PLUGIN_PATH \
        -u PHOSPHOR_PLACEMENT_SOCKET -u PLASMAZONES_SOCKET -u PLASMAZONESD_SOCKET \
        XDG_CONFIG_HOME="$NEST/home/config" \
        XDG_DATA_HOME="$NEST/home/data" \
        XDG_CACHE_HOME="$NEST/home/cache" \
        XDG_STATE_HOME="$NEST/home/state" \
        XDG_DATA_DIRS="$xdg_data_dirs" \
        PHOSPHOR_SOCKET="$ipc_sock" \
        QT_LOGGING_RULES="$log_rules" \
        QT_FORCE_STDERR_LOGGING=1 \
        "${kenv_args[@]}" \
        setsid dbus-run-session --config-file="$NEST/dbus-session.conf" -- bash -c "
            set -e
            {
                echo \"export DBUS_SESSION_BUS_ADDRESS='\$DBUS_SESSION_BUS_ADDRESS'\"
                cat $(shell_quote "$NEST/env.sh.static")
            } > $(shell_quote "$NEST/env.sh.tmp")
            mv $(shell_quote "$NEST/env.sh.tmp") $(shell_quote "$NEST/env.sh")
            echo \$\$ > $(shell_quote "$NEST/phosphor.pid")
            echo \$\$ > $(shell_quote "$NEST/daemon.pid")
            exec $pcmd_quoted
        " > "$klog" 2>&1 < /dev/null &
    SESSION_PID=$!

    local up=0 owner
    for _ in $(seq 60); do
        if [ -r "$NEST/env.sh" ] && [ -S "$ipc_sock" ]; then
            owner=$(ipc_owner)
            if [ -n "$owner" ] && [ "$(cat "/proc/$owner/comm" 2>/dev/null)" = "phosphor" ]; then
                if "$PHOSPHOR_BUILD/bin/phosphorctl" --socket "$ipc_sock" call placement.status 2>/dev/null \
                    | grep -Eq '"running"[[:space:]]*:[[:space:]]*true'; then
                    echo "$owner" > "$NEST/phosphor.pid"
                    echo "$owner" > "$NEST/daemon.pid"
                    up=1
                    break
                fi
            fi
        fi
        kill -0 "$SESSION_PID" 2>/dev/null || break
        sleep 0.5
    done
    if [ "$up" != 1 ]; then
        echo "phosphor session did not come up (owner='$(ipc_owner 2>/dev/null)', sock='$ipc_sock')" >> "$slog"
        tail -20 "$klog" >> "$slog"
        stop_session
        return 1
    fi
    return 0
}
# ipc_owner -> the kernel-verified peer pid listening on the session's placement IPC socket, empty
# when nobody listens on it.
ipc_owner() {
    (
        [ -r "$NEST/env.sh" ] && . "$NEST/env.sh" || return 1
        local sock
        if [ "$HOST" = phosphor ]; then
            sock="${PHOSPHOR_SOCKET:-$NEST/phosphor.sock}"
        else
            sock="$XDG_RUNTIME_DIR/plasmazones-$WAYLAND_DISPLAY.sock"
            [ -S "$sock" ] || sock="$XDG_RUNTIME_DIR/phosphor-placement-$WAYLAND_DISPLAY.sock"
        fi
        [ -S "$sock" ] || return 1
        python3 -c '
import socket, struct, sys
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.settimeout(2.0)
try:
    s.connect(sys.argv[1])
    pid, _, _ = struct.unpack("3i", s.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
    if pid > 0:
        print(pid)
except OSError:
    sys.exit(1)
finally:
    s.close()
' "$sock" 2>/dev/null
    )
}
# daemon_is_ours: the process listening on the session's placement IPC socket is daemon.sh's daemon.
daemon_is_ours() {
    local owner
    owner=$(ipc_owner)
    [ -n "$owner" ] && [ "$owner" = "$(cat "$NEST/daemon.pid" 2>/dev/null)" ] \
        && [ "$(cat "/proc/$owner/comm" 2>/dev/null)" = "plasmazonesd" ]
}

RESULTS=()
FAILED=0
UNSTAGED=0
LAST_NAME=""
LAST_RESULT=""
if [ -n "$(compositor_pid)" ]; then
    echo "a nested session is already running on socket $SOCKET; stopping it"
    stop_session || exit 1
fi
default_settle=15
[ "$HOST" = phosphor ] && default_settle=2
first=1
for name in "${RUN[@]}"; do
    read -r _ script outputs flags extra <<< "$(row "$name")"
    penv=()
    kenv=()
    after=""
    for tok in ${extra:-}; do
        case "$tok" in
        after=*) after="${tok#after=}" ;;
        kenv=*=*) kenv+=("${tok#kenv=}") ;;
        *=*) penv+=("$tok") ;;
        esac
    done
    start=$(date +%s)
    result=""
    reason=""
    nofi=0
    nouc=0
    notw=0
    case "$flags" in *F*) [ "$HOST" = kwin ] && [ -z "$FI" ] && nofi=1 ;; esac
    case "$flags" in *T*)
        if [ "$HOST" = kwin ]; then
            [ -n "$TW" ] || notw=1
            # drestart (lib.sh) starts the daemon again with the same library.
            penv+=("PZR_DAEMON_PRELOAD=$TW")
        fi
        ;;
    esac
    case "$flags" in *U*) [ -n "$UC" ] || nouc=1 ;; esac
    if [ -n "$after" ] && { [ "$LAST_NAME" != "$after" ] || [ "$LAST_RESULT" != PASS ]; }; then
        result=STAGING-FAILED
        reason="needs $after to pass immediately before it"
    elif [ "$HOST" = phosphor ] && [[ "$flags" == *[FTN]* ]]; then
        result=STAGING-FAILED
        reason="flags '$flags' require --host kwin"
    elif [ "$nofi" = 1 ]; then
        result=STAGING-FAILED
        reason="fakeinput did not build"
    elif [ "$nouc" = 1 ]; then
        result=STAGING-FAILED
        reason="untiledclient did not build"
    elif [ "$notw" = 1 ]; then
        result=STAGING-FAILED
        reason="$TW_FAIL"
    else
        [ "$first" = 1 ] || sleep "${PZR_SETTLE:-$default_settle}"
        first=0
        echo "=== $name: $script, host $HOST, $outputs output(s), flags $flags${penv[*]:+, ${penv[*]}}${kenv[*]:+, compositor ${kenv[*]}}"
        launch_ok=0
        if [ "$HOST" = phosphor ]; then
            launch_phosphor "$name" "$outputs" "$flags" "${kenv[@]}" && launch_ok=1
        else
            launch "$name" "$outputs" "$flags" "${kenv[@]}" && launch_ok=1
        fi
        if [ "$launch_ok" != 1 ]; then
            result=STAGING-FAILED
            reason="the nested session or its daemon did not start (see $name.session.log)"
        else
            # The last probe's pre-restart daemon log must not be filed under this one, which may
            # end before it sources lib.sh, the other place that clears it.
            rm -f "$NEST/daemon.log.earlier"
            env "${penv[@]}" PZ_NESTED_BUILD="$BUILD" PZR_HOST="$HOST" PZR_FAKEINPUT="$FI" PZR_UNTILED="$UC" PZR_X11_BEFORE="$X11_BEFORE" PZR_HOST_DISPLAY="$HOST_DISPLAY" \
                bash "$HERE/probes/$script" "$NEST" "$OUT/$name.kwin.log" > "$OUT/$name.out" 2>&1 < /dev/null
            rc=$?
            if [ "$HOST" = phosphor ]; then
                cp "$OUT/$name.kwin.log" "$OUT/$name.daemon.log" 2>/dev/null
            else
                cp "$NEST/daemon.log" "$OUT/$name.daemon.log" 2>/dev/null
            fi
            [ -f "$NEST/daemon.log.earlier" ] && cp "$NEST/daemon.log.earlier" "$OUT/$name.daemon-earlier.log"
            reason=$(grep "^RESULT: " "$OUT/$name.out" | tail -1 | sed 's/^RESULT: [A-Z-]* *//')
            case "$rc" in
            0) result=PASS ;;
            1) result=FAIL ;;
            2) result=STAGING-FAILED ;;
            *)
                result=FAIL
                reason="the probe exited with status $rc"
                ;;
            esac
            grep "FAIL: \|^STAGING FAILED: " "$OUT/$name.out" | sed 's/^/  /'
        fi
        stop_session
    fi
    case "$result" in
    FAIL) FAILED=$((FAILED + 1)) ;;
    STAGING-FAILED) UNSTAGED=$((UNSTAGED + 1)) ;;
    esac
    echo "=== $name: $result $reason"
    RESULTS+=("$(printf '%-44s %-15s %4ss  %s' "$name" "$result" "$(($(date +%s) - start))" "$reason")")
    LAST_NAME="$name"
    LAST_RESULT="$result"
done

{
    printf '%-44s %-15s %5s  %s\n' PROBE RESULT TIME DETAIL
    printf '%s\n' "${RESULTS[@]}"
    echo "${#RUN[@]} run: $((${#RUN[@]} - FAILED - UNSTAGED)) passed, $FAILED failed, $UNSTAGED could not stage"
    echo "logs: $OUT"
} | tee "$OUT/summary.txt"
[ "$FAILED" -gt 0 ] && exit 1
[ "$UNSTAGED" -gt 0 ] && exit 2
exit 0
