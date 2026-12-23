#!/bin/sh
# Clear Skies' AppImage, tested the way players use it:
#   tests/appimage_test.sh dist/ClearSkies-<version>-x86_64.AppImage
# 1. the command line (--help, --list, --preset ... --no-play), with settings in ~/.config/ClearSkies
# 2. the window: drawn to a PNG (build/appimage-test/*.png), and opened on X (xvfb-run, when there is one)
# 3. Steam's launch options (ClearSkies.AppImage %command%): every preset, through the layer inside the AppImage
# 4. Play: --play starts a FAKE game (tests/fake_savage_wind.sh, not Savage Wind) with the layer on
# 5. Play TOTK: the same fake game named totk (not TOTK), with the layer's TOTK profile and Clear Skies' own shaderc
# Needs a Vulkan driver (Mesa's lavapipe is enough), the system's shaderc and a C compiler for the layer test.
set -eu
APP=$(readlink -f "$1")
ROOT=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd -P)
WORK=$ROOT/build/appimage-test
rm -rf "$WORK" && mkdir -p "$WORK/home" "$WORK/sw-data/extracted/romfs"
# Nothing may open on a desktop: an error box there would wait for a click. (Without WAYLAND_DISPLAY, zenity still finds
# the desktop's wayland-0 in XDG_RUNTIME_DIR.)
unset DISPLAY WAYLAND_DISPLAY
mkdir -m 700 "$WORK/run" && export XDG_RUNTIME_DIR="$WORK/run"
cc -O2 -o "$WORK/layer_test" "$ROOT/tests/layer_test.c" -ldl
cp "$ROOT/tests/fake_savage_wind.sh" "$WORK/" && chmod +x "$WORK/fake_savage_wind.sh"
export HOME="$WORK/home" APPIMAGE_EXTRACT_AND_RUN=1 SAVAGEWIND_DATA_ROOT="$WORK/sw-data"
unset XDG_CONFIG_HOME
CONF=$HOME/.config/ClearSkies
fail() { echo "FAIL: $*"; exit 1; }

echo "== command line"
"$APP" --help | grep -q 'Savage Wind' || fail "--help"
[ "$("$APP" --list | wc -l)" = 21 ] || fail "--list should show 21 looks"
"$APP" --preset filmic --no-play >/dev/null || fail "--preset filmic --no-play"
grep -q '^preset = filmic' "$CONF/clearskies.ini" || fail "the preset wasn't saved to $CONF/clearskies.ini"
grep -q '^;   cobalt ' "$CONF/clearskies.ini" || fail "the first run didn't start from the shipped clearskies.ini"
printf 'Exposure = 0.9\r\n' >"$WORK/changed" && sed -i "/^preset = /r $WORK/changed" "$CONF/clearskies.ini"  # (somebody's setting)
"$APP" --preset cobalt --no-play >/dev/null
grep -q '^preset = cobalt' "$CONF/clearskies.ini" && grep -q '^Exposure = 0.9' "$CONF/clearskies.ini" || fail "a later start lost a changed setting"
sed -i '/^Exposure = 0.9/d' "$CONF/clearskies.ini"
if "$APP" --preset nonsense --no-play 2>/dev/null; then fail "an unknown preset was accepted"; fi
echo ok

echo "== the window"
"$APP" --screenshot "$WORK/window.png" || fail "--screenshot"
"$APP" --screenshot "$WORK/window-list.png" --open-list || fail "--screenshot --open-list"
if command -v xvfb-run >/dev/null 2>&1; then
    xvfb-run -a "$APP" --smoke || fail "the window didn't open on X"
fi
echo ok

echo "== Steam's launch options, every preset"
failed=0 count=0
for p in off $("$APP" --list | awk '$1 != "off" { print $1 }'); do
    count=$((count + 1))
    "$APP" --preset "$p" --no-play >/dev/null
    rm -f "$CONF/clearskies.log"
    if out=$("$APP" "$WORK/layer_test" 2>&1); then code=0; else code=$?; fi
    log=$(cat "$CONF/clearskies.log" 2>/dev/null || true)
    replaced=$(printf '%s\n' "$log" | grep -c 'replaces the tone-mapping composite' || true)
    ok=0
    if [ "$code" = 0 ] && printf '%s' "$log" | grep -q 'loaded into'; then
        if [ "$p" = off ]; then [ "$replaced" = 0 ] && ok=1
        else [ "$replaced" = 1 ] && printf '%s' "$log" | grep -q 'compiled' && ok=1; fi
    fi
    if [ "$ok" = 1 ]; then printf '%-20s ok\n' "$p"
    else failed=$((failed + 1)); printf '%-20s FAIL\n%s\n%s\n' "$p" "$out" "$log"; fi
done
[ "$failed" = 0 ] || fail "$failed of $count presets"
echo "all $count presets ok"

echo "== Play (a fake game, not Savage Wind)"
"$APP" --preset serfrost --game "$WORK/fake_savage_wind.sh" --no-play >/dev/null
rm -f "$CONF/clearskies.log"
"$APP" --play || fail "--play"
grep -q 'replaces the tone-mapping composite' "$CONF/clearskies.log" || fail "--play: Clarity wasn't swapped in"
echo ok

echo "== Play, and the game doesn't load the layer: the log says so, not an older run's"
printf '#!/bin/sh\nexit 0\n' >"$WORK/no_vulkan.sh" && chmod +x "$WORK/no_vulkan.sh"
"$APP" --game "$WORK/no_vulkan.sh" --no-play >/dev/null
"$APP" --play || fail "--play (no layer)"
grep -q "hasn't loaded Clear Skies yet" "$CONF/clearskies.log" || fail "--play (no layer): the log doesn't say so"
if grep -q 'replaces the tone-mapping' "$CONF/clearskies.log"; then fail "--play (no layer): an older run's log is still there"; fi
"$APP" --game "$WORK/fake_savage_wind.sh" --no-play >/dev/null
echo ok

echo "== Play TOTK (the fake game again, named totk: not TOTK)"
cp "$WORK/fake_savage_wind.sh" "$WORK/totk"
"$APP" --game "$WORK/totk" --no-play | grep -q '(TOTK)' || fail "--game .../totk wasn't taken for TOTK"
grep -q '^play = totk' "$CONF/clearskies.ini" || fail "play = totk wasn't saved"
grep -q '^game = .*fake_savage_wind.sh' "$CONF/clearskies.ini" || fail "choosing TOTK lost the Savage Wind path"
"$APP" --screenshot "$WORK/window-totk.png" || fail "--screenshot with TOTK chosen"
rm -f "$CONF/clearskies.log"
# (like TOTK's port, the fake game brings no shaderc: Clear Skies' own must be used)
CLEARSKIES_GAME=totk LAYER_TEST_NO_GAME_SHADERC=1 "$APP" --play || fail "--play (TOTK)"
grep -q 'game: TOTK' "$CONF/clearskies.log" || fail "--play (TOTK): the layer didn't use TOTK's profile"
grep -q 'using shaderc next to Clear Skies' "$CONF/clearskies.log" || fail "--play (TOTK): Clear Skies' own shaderc wasn't used"
grep -q 'replaces the tone-mapping composite' "$CONF/clearskies.log" || fail "--play (TOTK): Clarity wasn't swapped in"
"$APP" --game "$WORK/fake_savage_wind.sh" --no-play | grep -q '(Savage Wind)' || fail "back to Savage Wind"
echo ok
echo "all AppImage tests passed"
