#!/usr/bin/env bash
# Draws every picture of main/art.c into PNG files and writes the sounds of main/synth.c as WAV (default: build/art/), to
# compare with the prototype and to listen to. Not part of the host tests: run it by hand after changing them.
set -euo pipefail
cd "$(dirname "$0")"
OUT=${1:-../build/art}
mkdir -p "$OUT"
cc -std=c11 -O2 -Wall -Wextra -Werror -o "$OUT/render_art" render_art.c ../main/art.c -lm
"$OUT/render_art" "$OUT"
cc -std=c11 -O2 -Wall -Wextra -Werror -o "$OUT/render_sound" render_sound.c ../main/synth.c -lm
"$OUT/render_sound" "$OUT"
cc -std=c11 -O2 -Wall -Wextra -Wno-unused-function -o "$OUT/render_icon" render_icon.c -lm
"$OUT/render_icon" "$OUT/icon.ppm"
python3 -I - "$OUT" <<'PY'
import glob, os, struct, sys, zlib
def png(path, w, h, rgb):
    raw = b''.join(b'\0' + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    def chunk(k, b): return struct.pack('>I', len(b)) + k + b + struct.pack('>I', zlib.crc32(k + b) & 0xFFFFFFFF)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))
for p in sorted(glob.glob(os.path.join(sys.argv[1], '*.ppm'))):
    data = open(p, 'rb').read()
    head, rest = data.split(b'\n255\n', 1)
    w, h = map(int, head.split()[1:3])
    png(p[:-4] + '.png', w, h, rest)
    os.remove(p)
print('PNG 在', sys.argv[1])
PY
