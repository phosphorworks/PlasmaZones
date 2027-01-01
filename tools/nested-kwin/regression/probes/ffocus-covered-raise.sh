#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ffocus-covered-raise: with Animations.FocusedMode at covered or revealed, the window focus leg
# starts only for the window that gets the focus when it comes to the front over a window that
# covered it, and revealed gives that leg the reveal mask. Runner: 1 output, S.
# Staging: two 600x400 windows, a and b, first with b over part of a, then side by side with a
#   gap, then b moved over part of a again.
#   Each step activates a window through KWin scripting (workspace.activeWindow), which raises it
#   and then focuses it, as a click does. No shader is assigned to the focus event in a fresh
#   session, so every leg the effect starts logs 'tryBeginShader[ "window.appearance.focus" ]' and
#   returns, and those lines are what is counted. Each leg of the covered and revealed modes also
#   logs 'focused raise:' with the caption of its window. The reveal mask goes only on a leg that
#   installs, so the revealed step assigns the fade pack to the focus event, counts the
#   'focused reveal:' lines in place of the legs, then assigns the surface-extent bounce pack, and
#   then puts the tree back. To focus a window before it is raised, as raise on release and auto
#   raise do, one script focuses it while it is kept below and then lets it back up. To lower a
#   window without a focus change, a script keeps it below.
# Asserts: in a fresh session the mode is always, the default. At covered, after the effect loads
#   again while b covers a, raising a over b starts one leg on a, with no later mode change from the
#   daemon. So the effect takes its first stack when it learns the mode. Control, at always,
#   swapping focus between the side-by-side windows starts a leg per swap. The daemon refuses a mode
#   it does not know. At covered, the same swaps start none, raising a over b while b covers it
#   starts one on a, raising b back over a starts one, and focusing a first and raising it after
#   starts one on a. Lowering b under a while b keeps the focus starts none. Focusing a window p
#   whose dialog stays above it, while b covers both, starts one on p and none on the dialog. At
#   revealed, each raise of a and b installs one leg with the reveal mask, and a surface-extent pack
#   plays the whole window with no mask. A surface-extent pack that reads iCoverCount (covers.glsl)
#   gets the covers instead, and a capture during its leg shows them where b covered a and not
#   beside it. None start for a restored from minimized and raised over b in one script, and one
#   starts when the raise comes a second after the restore. None start for a minimized a that is
#   activated, as the taskbar does, and one starts when b is raised over a after it. None start for
#   a switch to another desktop and back, for focus swaps between a and b snapped into neighboring
#   zones of COLS3, or for a window that opens on top of the others. The same rule holds on the
#   other placement modes: in an autotiling monocle stack each focus change starts one, between bsp
#   tiles none, and between scrolling columns none. On each of these scenes always starts a leg per
#   focus change with no covered raise, and revealed gives the mask only to a covered raise. Raising
#   a column over a floating window starts one, and at revealed its leg gets the reveal mask. When
#   the effect loads while no window has the focus, the load starts none and the next raise of a
#   over c starts one.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
python3 -I -c 'import dbus, PIL' 2>/dev/null || stage_fail "the probe needs dbus-python and Pillow"
FOCUSLEG='tryBeginShader\[ "window\.appearance\.focus" \]'
focuslegs() { elog "$FOCUSLEG" | wc -l; }
reveals() { elog 'focused reveal:' | wc -l; }
unmasked() { elog 'focused unmasked:' | wc -l; }
# raised CAPTION: the legs of the covered and revealed modes that played on the window CAPTION
raised() { elog "focused raise: \"$1\"\$" | wc -l; }

# A pack that handles the covers itself: it paints each 50 px tile that a cover touches red, and
# shows the rest of the window as it is. The effect finds it when it loads again below.
PACK="$XDG_DATA_HOME/phosphor-works/shaders/animations/probe-covers"
mkdir -p "$PACK"
cat >"$PACK/metadata.json" <<'EOF'
{
    "id": "probe-covers",
    "name": "Probe Covers",
    "description": "Paints the covered tiles of the window red.",
    "author": "Phosphor Works",
    "version": "1.0",
    "category": "Fade",
    "fragmentShader": "effect.frag",
    "fboExtent": "surface"
}
EOF
cat >"$PACK/effect.frag" <<'EOF'
#include <anchor_remap.glsl>
#include <covers.glsl>

vec4 pTransition(vec2 uv, float t) {
    vec2 auv = anchorRemap(uv);
    bool inWindow = all(greaterThanEqual(auv, vec2(0.0))) && all(lessThanEqual(auv, vec2(1.0)));
    vec4 c = inWindow ? surfaceColor(auv) : vec4(0.0);
    vec2 tile = floor(uv * iResolution / 50.0) * 50.0;
    vec2 v[12];
    for (int i = 0; i < 12; ++i) {
        v[i] = tile;
    }
    v[1] = tile + vec2(50.0, 0.0);
    v[2] = tile + vec2(50.0, 50.0);
    v[3] = tile + vec2(0.0, 50.0);
    if (iCoverCount > 0 && coverTouchesPolygon(v, 4)) {
        c = vec4(c.a, 0.0, 0.0, c.a);
    }
    return c;
}
EOF

open a 600 400
open b 600 400
moveto a 100 100
moveto b 400 100
sleep 1.5
echo "staged: a $(geo a) | b $(geo b)"
[ -n "$(geo a)" ] && [ -n "$(geo b)" ] || stage_fail "a window never mapped"

echo "== covered, a raised over b after the effect loads again"
check "the mode in a fresh session" "$(getsetting animationFocusedMode)" = always
gsetting_ok animationFocusedMode "<'covered'>"
activate b 1
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect kwin_effect_plasmazones >/dev/null
sleep 1
[ "$(qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.isEffectLoaded kwin_effect_plasmazones)" = false ] \
    || stage_fail "the effect did not unload"
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect kwin_effect_plasmazones >/dev/null
sleep 4
[ "$(qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.isEffectLoaded kwin_effect_plasmazones)" = true ] \
    || stage_fail "the effect did not load again"
emark
activate a 1
check "legs started by raising a over b after the load" "$(focuslegs)" -eq 1
check "raises played on a after the load" "$(raised a)" -eq 1

gsetting_ok animationFocusedMode "<'always'>"
moveto b 800 100
sleep 1
echo "side by side: a $(geo a) | b $(geo b)"

echo "== control: always, focus swaps between windows that do not overlap"
activate a
emark
activate b 1
activate a 1
check "legs started by two swaps at always" "$(focuslegs)" -ge 2

echo "== a mode the daemon does not know"
check "answer to settings.set of an unknown mode" "$(gsetting animationFocusedMode "<'sometimes'>" || true)" '~' "INVALID_ARG"

echo "== covered, the same swaps"
gsetting_ok animationFocusedMode "<'covered'>"
sleep 1
emark
activate b 1
activate a 1
check "legs started by two swaps between windows that do not overlap" "$(focuslegs)" -eq 0

echo "== b moved over part of a, then a raised over it"
activate b 1
moveto b 400 250
sleep 1
echo "  a $(geo a) | b $(geo b) | active $(activecap)"
case "$(activecap)" in *b*) ;; *) stage_fail "b is not the active window before the raise" ;; esac
emark
activate a 1
check "legs started by raising a over b, which covers it" "$(focuslegs)" -eq 1
check "raises played on a" "$(raised a)" -eq 1
emark
activate b 1
check "legs started by raising b back over a" "$(focuslegs)" -eq 1
check "reveal masks at covered" "$(reveals)" -eq 0

echo "== covered, a focused first and raised over b after (raise on release, auto raise)"
emark
on a 'w[i].keepBelow = true; workspace.activeWindow = w[i]; w[i].keepBelow = false;'
sleep 1
case "$(activecap)" in a) ;; *) stage_fail "a is not the active window after the focus" ;; esac
check "legs started by focusing a, then raising it over b" "$(focuslegs)" -eq 1
check "raises played on a" "$(raised a)" -eq 1

echo "== covered, b lowered under a while b keeps the focus"
activate b 1
emark
on b 'w[i].keepBelow = true;'
sleep 1
case "$(activecap)" in b) ;; *) stage_fail "b lost the focus when it was lowered" ;; esac
check "legs started by uncovering a without the focus" "$(focuslegs)" -eq 0
on b 'w[i].keepBelow = false;'
activate b 1

echo "== revealed, a raised over b again, with the fade pack on the focus event"
TREE0=$(getsetting shaderProfileTree)
case "$TREE0" in "{"*) ;; *) TREE0='{}' ;; esac
# focus_tree PACK: TREE0 with PACK assigned to the focus event
focus_tree() {
    printf '%s' "$TREE0" | python3 -I -c '
import json, sys
t = json.load(sys.stdin)
o = [e for e in t.get("overrides", []) if e.get("path") != "window.appearance.focus"]
o.append({"path": "window.appearance.focus", "profile": {"effectId": sys.argv[1]}})
t["overrides"] = o
print(json.dumps(t, separators=(",", ":")))' "$1"
}
gsetting_ok shaderProfileTree "<'$(focus_tree fade)'>"
gsetting_ok animationFocusedMode "<'revealed'>"
sleep 1
emark
activate a 1
check "reveal masks given to the leg of a raised over b at revealed" "$(reveals)" -eq 1
emark
activate b 1
check "reveal masks given to the leg of b raised back over a at revealed" "$(reveals)" -eq 1

echo "== revealed, with the surface-extent bounce pack on the focus event"
gsetting_ok shaderProfileTree "<'$(focus_tree bounce)'>"
sleep 1
emark
activate a 1
check "reveal masks given to a surface-extent leg" "$(reveals)" -eq 0
check "surface-extent legs that play the whole window" "$(unmasked)" -eq 1
activate b 1

# The same extent, in a pack that reads iCoverCount through covers.glsl. It handles the covers, so
# its leg gets them and does not play the whole window.
echo "== revealed, with a surface-extent pack that handles the covers on the focus event"
gsetting_ok shaderProfileTree "<'$(focus_tree probe-covers)'>"
sleep 1
emark
activate a 1
check "legs that get the covers, with a pack that handles them" "$(reveals)" -eq 1
check "surface-extent legs that play the whole window" "$(unmasked)" -eq 0
activate b 1

# The same raise in slow motion, with a capture while the leg runs. The pack paints what a cover
# touches, so the pixels show that the covers reach the shader and sit in the right place.
echo "== the same pack, captured during its leg"
DURATION0=$(getsetting animationDuration)
gsetting_ok animationDuration "<2000>"
sleep 1
read -r AX AY AW AH <<< "$(rect "$(geo a)")"
read -r BX BY _ _ <<< "$(rect "$(geo b)")"
SHOT="$NEST/ffocus-covers.png"
# No pause here: the activation itself takes about a second of the two that the leg runs.
activate a 0
python3 "$PZR_REPO/tools/nested-kwin/capture-output.py" Virtual-0 "$SHOT" >/dev/null \
    || stage_fail "the capture of Virtual-0 failed"
# redat X Y: yes when the pixel at X Y is the red of the pack
redat() {
    python3 -I -c '
import sys
from PIL import Image
r, g, b = Image.open(sys.argv[1]).getpixel((int(sys.argv[2]), int(sys.argv[3])))
print("yes" if r > 200 and g < 40 and b < 40 else "no")' "$SHOT" "$1" "$2"
}
check "the part of a that b covered is red" "$(redat $(((BX + AX + AW) / 2)) $(((BY + AY + AH) / 2)))" = yes
check "the covered part is red near the corner of b" "$(redat $((BX + 20)) $((BY + 20)))" = yes
check "a is red left of b" "$(redat $((BX - 70)) $((BY + 60)))" = no
check "a is red above b" "$(redat $((BX + 60)) $((BY - 70)))" = no
check "the screen is red below a, in the extent of the pack" "$(redat $((BX - 70)) $((AY + AH + 30)))" = no
gsetting_ok animationDuration "<$DURATION0>"
sleep 2
activate b 1
gsetting_ok shaderProfileTree "<'$TREE0'>"
gsetting_ok animationFocusedMode "<'covered'>"
sleep 1.5

# One act, as a script or applet does it: the restore leaves a under b, and the raise follows at
# once. The un-minimize leg already shows a, so the raise that ends the restore starts none.
echo "== a minimized, then restored and raised over b, which still covers it, in one script"
on a 'w[i].minimized = true;'
sleep 1
emark
on a 'w[i].minimized = false; workspace.activeWindow = w[i];'
sleep 1
case "$(activecap)" in *a*) ;; *) stage_fail "a is not the active window after the restore" ;; esac
check "legs started by restoring a from minimized and raising it" "$(focuslegs)" -eq 0

# A raise that comes a second after the restore is the user's, and it plays.
echo "== a minimized, restored under b, then raised over b a second later"
activate b 1
on a 'w[i].minimized = true;'
sleep 1
on a 'w[i].minimized = false;'
sleep 1
emark
activate a 1
case "$(activecap)" in *a*) ;; *) stage_fail "a is not the active window after the late raise" ;; esac
check "legs started by raising a over b a second after its restore" "$(focuslegs)" -eq 1
check "raises played on a after its restore" "$(raised a)" -eq 1

# The taskbar's shape: activating a minimized window raises it while it is still minimized and
# unminimizes it after, so the restack that puts a on top happens before a counts as a window.
echo "== a minimized, restored by activating it, then b raised over it"
on a 'w[i].minimized = true;'
sleep 1
emark
activate a 1
case "$(activecap)" in *a*) ;; *) stage_fail "a is not the active window after activating it minimized" ;; esac
check "legs started by restoring a through activation" "$(focuslegs)" -eq 0
emark
activate b 1
check "legs started by raising b over a, which covers it, after the restore" "$(focuslegs)" -eq 1

echo "== covered, p with a dialog that stays above it, both under b, then p focused"
client dialog_gtk.py p 600 400
moveto p 900 450
moveto p-dialog 1050 550
moveto b 950 480
sleep 1
echo "  p $(geo p) | p-dialog $(geo p-dialog) | b $(geo b)"
[ -n "$(geo p)" ] && [ -n "$(geo p-dialog)" ] || stage_fail "p or its dialog never mapped"
activate b 1
emark
activate p 1
case "$(activecap)" in p) ;; *) stage_fail "p is not the active window after the focus" ;; esac
check "legs started by focusing p under b" "$(focuslegs)" -eq 1
check "raises played on p" "$(raised p)" -eq 1
check "raises played on its dialog" "$(raised p-dialog)" -eq 0
on p-dialog 'w[i].closeWindow();'
on p 'w[i].closeWindow();'
moveto b 400 250
sleep 1

echo "== a desktop switch away and back"
newdesk 1 D2
emark
desk 2
desk 1
check "legs started by switching to desktop 2 and back" "$(focuslegs)" -eq 0

echo "== a and b snapped side by side into zones"
setting snapAssistEnabled false
assign Virtual-0 "$COLS3"
sleep 1.5
ids
AU=$(uuid a)
BU=$(uuid b)
[ -n "$AU" ] && [ -n "$BU" ] || stage_fail "no window ids for a and b"
pzctl placement moveToZone "org.pz.plain|$AU" 1 Virtual-0 >/dev/null
pzctl placement moveToZone "org.pz.plain|$BU" 2 Virtual-0 >/dev/null
sleep 2
echo "  a $(geo a) | b $(geo b)"
case "$(zoneof "org.pz.plain|$AU")$(zoneof "org.pz.plain|$BU")" in "{"*"}{"*"}") ;; *) stage_fail "a and b did not both snap" ;; esac
emark
activate a 1
activate b 1
activate a 1
check "legs started by three swaps between snapped windows" "$(focuslegs)" -eq 0

echo "== a new window that opens on top"
emark
open c 600 400
sleep 1.5
[ -n "$(geo c)" ] || stage_fail "c never mapped"
check "legs started by c opening over a and b" "$(focuslegs)" -eq 0

# The rule is the same on every placement mode. A tiling or scrolling screen places the windows
# itself, so only the windows it stacks over each other, or a floating window, can cover another.
echo "== autotiling, a, b and c in a monocle stack"
assign Virtual-0 "autotile:monocle"
sleep 2
activate c 1
echo "  a $(geo a) | b $(geo b) | c $(geo c)"
emark
activate a 1
activate b 1
check "legs started by two focus changes in a monocle stack" "$(focuslegs)" -eq 2
check "raises played on a in the monocle stack" "$(raised a)" -eq 1
check "raises played on b in the monocle stack" "$(raised b)" -eq 1
# mode_check FIRST SECOND LABEL MASKS: the other two choices on the same scene. FIRST must not be
# the active window. At always, focusing FIRST and then SECOND starts a leg each with no covered
# raise. At revealed, with the fade pack, focusing FIRST again gives MASKS reveal masks.
mode_check() {
    gsetting_ok animationFocusedMode "<'always'>"
    sleep 1
    emark
    activate "$1" 1
    activate "$2" 1
    check "legs started by two focus changes at always, $3" "$(focuslegs)" -ge 2
    check "covered raises logged at always, $3" "$(elog 'focused raise:' | wc -l)" -eq 0
    gsetting_ok shaderProfileTree "<'$(focus_tree fade)'>"
    gsetting_ok animationFocusedMode "<'revealed'>"
    sleep 1
    emark
    activate "$1" 1
    check "reveal masks given to the leg of $1 at revealed, $3" "$(reveals)" -eq "$4"
    gsetting_ok shaderProfileTree "<'$TREE0'>"
    gsetting_ok animationFocusedMode "<'covered'>"
    sleep 1
}
mode_check a b "monocle stack" 1

echo "== autotiling, a, b and c tiled side by side (bsp)"
assign Virtual-0 "autotile:bsp"
sleep 2
echo "  a $(geo a) | b $(geo b) | c $(geo c)"
emark
activate a 1
activate b 1
activate c 1
activate a 1
check "legs started by four focus changes between tiled windows" "$(focuslegs)" -eq 0
mode_check c a "bsp tiles" 0

echo "== scrolling, a, b and c as columns"
assign Virtual-0 "scrolling:"
sleep 2
ids
echo "  strip $(striporder Virtual-0) | a $(geo a) | b $(geo b) | c $(geo c)"
[ "$(instrip a)$(instrip b)$(instrip c)" = yesyesyes ] || stage_fail "a, b and c are not all columns of the strip"
emark
activate a 1
activate b 1
activate c 1
activate a 1
check "legs started by four focus changes between columns" "$(focuslegs)" -eq 0
mode_check b a "scrolling columns" 0

# The strip scrolls to the column that gets the focus, so c floats first, then a gets the focus and
# comes into view, and c is moved over it.
echo "== scrolling, c floated over a, then a focused"
activate c 1
shortcut toggle_window_float
sleep 1.5
[ "$(instrip c)" = no ] || stage_fail "c did not float off the strip"
activate a 1.5
read -r AX AY _ <<< "$(rect "$(geo a)")"
[ "$AY" -lt 900 ] || stage_fail "a is not in view ($(geo a))"
moveto c $((AX + 100)) $((AY + 100))
activate c 1
echo "  a $(geo a) | c $(geo c) | strip $(striporder Virtual-0)"
case "$(activecap)" in c) ;; *) stage_fail "c is not the active window over a" ;; esac
emark
activate a 1
check "legs started by raising the column a over the floating c" "$(focuslegs)" -eq 1
check "raises played on a over the floating c" "$(raised a)" -eq 1

echo "== scrolling, revealed, a raised over the floating c with the fade pack on the focus event"
gsetting_ok shaderProfileTree "<'$(focus_tree fade)'>"
gsetting_ok animationFocusedMode "<'revealed'>"
sleep 1
activate c 1
emark
activate a 1
check "reveal masks given to the leg of the column a raised over c" "$(reveals)" -eq 1
gsetting_ok shaderProfileTree "<'$TREE0'>"
gsetting_ok animationFocusedMode "<'covered'>"
sleep 1

# The bring-up fallback: when the effect loads while no window has the focus, it reports the top
# window to the daemon in place of the active one. That report is not a focus change, so it starts
# no leg, and the first real focus change after the load plays as usual.
echo "== the effect loads while no window has the focus"
activate c 1
js 'workspace.activeWindow = null;'
sleep 1
case "$(activecap)" in "(none)") ;; *) stage_fail "a window still has the focus ($(activecap))" ;; esac
emark
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect kwin_effect_plasmazones >/dev/null
sleep 1
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect kwin_effect_plasmazones >/dev/null
sleep 4
[ "$(qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.isEffectLoaded kwin_effect_plasmazones)" = true ] \
    || stage_fail "the effect did not load again"
check "legs started by the load with no window focused" "$(focuslegs)" -eq 0
emark
activate a 1
check "legs started by raising a over c after the load" "$(focuslegs)" -eq 1
check "raises played on a after the load" "$(raised a)" -eq 1
finish
