#!/usr/bin/env bash
# Host tests for the app's logic (no device, no ESP-IDF needed): the timer, the Ogg reader with the real beds, and the
# pictures and sounds drawn once each (they must not crash; test/render.sh writes them out to look at and listen to).
set -euo pipefail
cd "$(dirname "$0")"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
CC="cc -std=c11 -Wall -Wextra -Werror -O1"
$CC -o "$OUT/test_wy" test_wy.c ../main/wy.c -lm
"$OUT/test_wy"
$CC -o "$OUT/test_oggmem" test_oggmem.c ../main/oggmem.c
"$OUT/test_oggmem"
$CC -o "$OUT/render_art" render_art.c ../main/art.c -lm
"$OUT/render_art" "$OUT" > /dev/null && echo "render_art: ok"
$CC -o "$OUT/render_sound" render_sound.c ../main/synth.c -lm
"$OUT/render_sound" "$OUT" > /dev/null && echo "render_sound: ok"
rm -rf "$OUT"
