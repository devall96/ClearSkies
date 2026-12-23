#!/bin/sh
# Clear Skies for Linux: runs build/layer_test once per preset with the layer on, and checks the layer's log, then
# build/render_test, which draws with each preset and checks that SDR stays SDR and HDR stays HDR.
#   tests/run_tests.sh [folder with libshaderc_shared.so.1]
# Without a folder the system's shaderc is used (Debian/Ubuntu libshaderc1, Fedora libshaderc, Arch shaderc). To use
# the one Savage Wind ships: ./Savage_Wind-*.AppImage --appimage-extract, then pass squashfs-root/usr/lib.
set -eu
ROOT=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd -P)
DIST=$ROOT/dist/ClearSkies-linux
TEST=$ROOT/build/layer_test
WORK=$ROOT/build/test
mkdir -p "$WORK"
if [ ! -x "$TEST" ] || [ ! -f "$DIST/libclearskies_layer.so" ]; then echo "run ./build.sh first"; exit 1; fi

presets="off $(awk '{ sub(/\r$/, "") } /^;   [a-z0-9_]+  +/ && $2 != "off" { print $2 }' "$DIST/clearskies.ini")"
export VK_ADD_LAYER_PATH="$DIST" VK_LAYER_PATH="$DIST" VK_INSTANCE_LAYERS=VK_LAYER_CLEARSKIES_savage_wind
export CLEARSKIES_INI="$WORK/clearskies.ini"
failed=0 count=0
for p in $presets; do
    count=$((count + 1))
    printf '[clarity]\r\npreset = %s\r\n' "$p" >"$CLEARSKIES_INI"
    rm -f "$WORK/clearskies.log"
    if out=$("$TEST" "$@" 2>&1); then code=0; else code=$?; fi
    log=$(cat "$WORK/clearskies.log" 2>/dev/null || true)
    replaced=$(printf '%s\n' "$log" | grep -c 'replaces the tone-mapping composite' || true)
    hdr=$(printf '%s\n' "$log" | grep -c "replaces Savage Wind's HDR tone-mapping" || true)
    # (Three forms of Savage Wind's HDR version: as written, optimised, and with 1 / 12.92 written out.)
    # (Clarity in Savage Wind's HDR version is its HDR program, compiled as well: two different programs)
    programs=$(printf '%s\n' "$log" | grep -o 'program [0-9a-f]\{8\}' | sort -u | wc -l)
    ok=0
    if [ "$code" = 0 ] && printf '%s' "$log" | grep -q 'loaded into'; then
        if [ "$p" = off ]; then [ "$replaced" = 0 ] && [ "$hdr" = 0 ] && ok=1
        else [ "$replaced" = 1 ] && [ "$hdr" = 3 ] && [ "$programs" = 2 ] && printf '%s' "$log" | grep -q 'compiled for HDR' && ok=1; fi
    fi
    if [ "$ok" = 1 ]; then printf '%-20s ok\n' "$p"
    else failed=$((failed + 1)); printf '%-20s FAIL\n%s\n%s\n' "$p" "$out" "$log"; fi
done
if [ "$failed" -gt 0 ]; then echo "$failed preset(s) failed"; exit 1; fi
echo "all $count presets ok"

# Savage Wind draws SDR with its HDR shader too (0.7.2: Bloom not 0 or 100%): the picture must be the SDR one there.
drawn=0
for p in $presets; do
    [ "$p" = off ] && continue
    printf '[clarity]\r\npreset = %s\r\n' "$p" >"$CLEARSKIES_INI"
    rm -f "$WORK/clearskies.log"
    if out=$(CLEARSKIES_GAME=savage_wind "$ROOT/build/render_test" "$@" 2>&1); then code=0; else code=$?; fi
    if [ "$code" = 77 ]; then echo "SDR and HDR pictures  $out"; break; fi
    if [ "$code" = 0 ] && grep -q "Clarity draws its SDR picture" "$WORK/clearskies.log"; then drawn=$((drawn + 1))
    else failed=$((failed + 1)); printf '%-20s FAIL (SDR and HDR pictures)\n%s\n' "$p" "$out"; fi
done
[ "$drawn" = 0 ] || echo "SDR and HDR pictures ok with $drawn presets"

# An HDR version the layer doesn't recognise (here: another knee): the log says that, and nothing about a picture of
# Clarity's there. (render_test's own checks fail then, as they should: the look is missing.)
if [ "$drawn" != 0 ]; then
    printf '[clarity]\r\npreset = serfrost\r\n' >"$CLEARSKIES_INI"
    rm -f "$WORK/clearskies.log"
    cat >"$WORK/unknown.frag" <<'EOF'
#version 460
layout(set = 1, binding = 32) uniform sampler2D t0;
layout(set = 1, binding = 33) uniform sampler2D t1;
layout(location = 0) in vec4 v0;
layout(location = 0) out vec4 c0;
layout(push_constant) uniform VkHdrParams { vec4 p[5]; } sw_hdr;
void main() {
    vec3 x = min(texture(t0, v0.xy).rgb, vec3(10000.0)) + texture(t1, v0.xy).rgb * sw_hdr.p[1].z;
    float l = x.r * 0.2989 + x.g * 0.5866 + x.b * 0.1144;
    c0 = vec4((vec3(1.0) - exp(-x)) * (l <= 0.05 ? l / 12.92 : l), 1.0);
}
EOF
    if CLEARSKIES_GAME=savage_wind RENDER_TEST_HDR="$WORK/unknown.frag" "$ROOT/build/render_test" "$@" >/dev/null 2>&1; then code=0; else code=$?; fi
    log=$(cat "$WORK/clearskies.log" 2>/dev/null || true)
    if [ "$code" = 1 ] && [ "$(printf '%s\n' "$log" | grep -c "doesn't recognise: the look")" = 1 ] &&
        ! printf '%s' "$log" | grep -q "SDR picture\|replaces Savage Wind's HDR"; then printf '%-20s ok\n' "unknown HDR shader"
    else failed=$((failed + 1)); printf '%-20s FAIL\n%s\n' "unknown HDR shader" "$log"; fi
fi

# Game profiles: TOTK's profile replaces only TOTK's composite, with Clarity built for its bindings.
check() {  # name, then a shell test on $log; prints ok or FAIL with the log
    if eval "$2"; then printf '%-20s ok\n' "$1"; else failed=$((failed + 1)); printf '%-20s FAIL\n%s\n' "$1" "$log"; fi
}
printf '[clarity]\r\npreset = serfrost\r\n' >"$CLEARSKIES_INI"
rm -f "$WORK/clearskies.log"
CLEARSKIES_GAME=totk "$TEST" "$@" >/dev/null 2>&1 || true
log=$(cat "$WORK/clearskies.log" 2>/dev/null || true)
check "game: totk" 'printf "%s" "$log" | grep -q "game: TOTK" && printf "%s" "$log" | grep -q "compiled" &&
    [ "$(printf "%s\n" "$log" | grep -c "replaces the tone-mapping composite")" = 1 ] &&
    [ "$(printf "%s\n" "$log" | grep -c "replaces TOTK.s HDR tone-mapping")" = 3 ] &&
    ! printf "%s" "$log" | grep -q "replaces Savage Wind"'

# A game without a matcher (Longshot: its own mods do it) leaves every shader alone and says why.
rm -f "$WORK/clearskies.log"
CLEARSKIES_GAME=longshot "$TEST" "$@" >/dev/null 2>&1 || true
log=$(cat "$WORK/clearskies.log" 2>/dev/null || true)
check "game: longshot" 'printf "%s" "$log" | grep -q "game: Longshot" && printf "%s" "$log" | grep -q "own mods" &&
    ! printf "%s" "$log" | grep -q "replaces"'

# The dump: each small fragment shader once, the known composites marked, and dump_report.py ranks the composite first.
printf '[clarity]\r\npreset = serfrost\r\n[debug]\r\ndump = 1\r\n' >"$CLEARSKIES_INI"
rm -rf "$WORK/clearskies-dump" "$WORK/clearskies.log"
CLEARSKIES_GAME=savage_wind "$TEST" "$@" >/dev/null 2>&1 || true
log=$(cat "$WORK/clearskies.log" 2>/dev/null || true)
index=$WORK/clearskies-dump/index.tsv
check "dump" '[ -f "$index" ] && [ "$(($(wc -l <"$index") - 1))" = 14 ] && [ "$(ls "$WORK/clearskies-dump" | grep -c "\.spv$")" = 14 ] &&
    awk -F "\t" "\$8 == 1 { a++ } \$8 == 2 { b++ } END { exit !(a == 1 && b == 3) }" "$index" &&
    printf "%s" "$log" | grep -q "replaces the tone-mapping composite"'
if command -v python3 >/dev/null 2>&1; then
    top=$(python3 -I "$ROOT/tools/dump_report.py" "$WORK/clearskies-dump" | awk 'NR == 4 { print $2 }')
    known=$(awk -F '\t' '$8 == 1 { print $1 }' "$index")
    log="top: $top, the composite: $known"
    check "dump_report" '[ -n "$top" ] && [ "$top" = "$known" ]'
fi

# clearskies.sh: a game that loads the layer leaves the layer's log, one that doesn't a log that says so.
SH=$WORK/clearskies-sh
rm -rf "$SH" && mkdir -p "$SH/extracted/romfs" && cp "$DIST"/* "$SH/"
printf '#!/bin/sh\nexit 0\n' >"$SH/no_vulkan.sh" && chmod +x "$SH/no_vulkan.sh"
export SAVAGEWIND_DATA_ROOT="$SH"
"$SH/clearskies.sh" --preset serfrost "$TEST" "$@" >/dev/null 2>&1 || true
log=$(cat "$SH/clearskies.log" 2>/dev/null || true)
check "clearskies.sh" 'printf "%s" "$log" | grep -q "replaces the tone-mapping" && ! printf "%s" "$log" | grep -q "loaded Clear Skies yet"'
"$SH/clearskies.sh" "$SH/no_vulkan.sh" >/dev/null 2>&1 || true
log=$(cat "$SH/clearskies.log" 2>/dev/null || true)
check "layer not loaded" 'printf "%s" "$log" | grep -q "loaded Clear Skies yet" && ! printf "%s" "$log" | grep -q "replaces"'
if [ "$failed" -gt 0 ]; then echo "$failed check(s) failed"; exit 1; fi
echo "game, dump and log checks ok"
