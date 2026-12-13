#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# S541 round U: build the splash-background renderer and render GIF + MP4 + PNG.
# Re-runnable for a later splash version: it always compiles the CURRENT src/ui/splash_logic.h,
# src/ui/boot_splash.cpp geometry and src/ui/theme.h colours.
#
# Usage: tools/splash_render/render.sh [output-dir]
# Default output: ~/Desktop/L2-splash-deep-space
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${1:-$HOME/Desktop/L2-splash-deep-space}"
FRAMES="$(mktemp -d "${TMPDIR:-/tmp}/l2-splash-bg-frames.XXXXXX")"
BIN="$FRAMES/splash_bg_render"
trap 'rm -rf "$FRAMES"' EXIT

mkdir -p "$OUT"

echo "[1/4] build"
g++ -std=c++17 -O2 -Wall -Wextra -I"$ROOT/src" \
    "$ROOT/tools/splash_render/splash_bg_render.cpp" -o "$BIN"

echo "[2/4] render 360 PPM frames (320x240, 30 fps, 12 s)"
"$BIN" "$FRAMES"
COUNT="$(find "$FRAMES" -maxdepth 1 -name 'frame_*.ppm' | wc -l)"
if [ "$COUNT" -ne 360 ]; then
  echo "expected 360 PPM frames, got $COUNT" >&2
  exit 1
fi

echo "[3/4] GIF (palettegen + paletteuse, 2x nearest, loop forever)"
# 640x480 nearest-neighbour so the pixels read like the device. Try 256 colours first; the
# budget is ~8 MB, so fall back to a smaller palette only if the GIF is too big.
make_gif() {
  local colors="$1"
  ffmpeg -hide_banner -loglevel error -y -framerate 30 \
      -i "$FRAMES/frame_%04d.ppm" \
      -vf "scale=640:480:flags=neighbor,palettegen=stats_mode=full:max_colors=$colors" \
      "$FRAMES/palette.png"
  ffmpeg -hide_banner -loglevel error -y -framerate 30 \
      -i "$FRAMES/frame_%04d.ppm" -i "$FRAMES/palette.png" \
      -lavfi "scale=640:480:flags=neighbor[x];[x][1:v]paletteuse=dither=none" \
      -loop 0 "$OUT/splash-bg.gif"
}
make_gif 256
GIF_BYTES="$(stat -c%s "$OUT/splash-bg.gif")"
if [ "$GIF_BYTES" -gt 8388608 ]; then
  echo "GIF is $GIF_BYTES bytes, retrying with 128 colours"
  make_gif 128
  GIF_BYTES="$(stat -c%s "$OUT/splash-bg.gif")"
fi
if [ "$GIF_BYTES" -gt 8388608 ]; then
  echo "GIF is $GIF_BYTES bytes, retrying with 64 colours"
  make_gif 64
  GIF_BYTES="$(stat -c%s "$OUT/splash-bg.gif")"
fi
if [ "$GIF_BYTES" -gt 8388608 ]; then
  echo "GIF still exceeds the ~8 MB budget ($GIF_BYTES bytes)" >&2
  exit 1
fi

echo "[4/4] MP4 + PNG still"
ffmpeg -hide_banner -loglevel error -y -framerate 30 \
    -i "$FRAMES/frame_%04d.ppm" \
    -vf "scale=640:480:flags=neighbor,format=yuv420p" \
    -c:v libx264 -preset slow -crf 18 -movflags +faststart -an \
    "$OUT/splash-bg.mp4"

# Frame 121 is t = 121 * 33 ms = 3.993 s, the frame nearest to the 4 s mark.
ffmpeg -hide_banner -loglevel error -y -i "$FRAMES/frame_0121.ppm" \
    -vf "scale=640:480:flags=neighbor" -frames:v 1 \
    "$OUT/splash-bg-still.png"

cat > "$OUT/README.txt" <<'EOF'
L2 OM Lite - boot splash background animation (reference render)

WHAT THIS IS
  The deep-space boot splash of OM Lite, BACKGROUND ONLY: sky, stars, node halos,
  shooting-star trails and heads, and the amber landing rings. There is deliberately
  NO text plate, NO "OM Lite", NO "DON'T PANIC" and NO version line. Because the text
  plate is absent, no star is dimmed under it: every star twinkles at full brightness.

  Rendered from the firmware's own pure logic (src/ui/splash_logic.h: fixed starfield,
  node table, seeded shooting-star scheduler, twinkle, rings) and colours
  (src/ui/theme.h kSplash*), mirroring src/ui/boot_splash.cpp's drawFrame call for call.

FROZEN CODE VERSION
  Repository: /home/slofi/src/l2-om-lite
  Tag:        splash-deep-space-v1
  Commit:     642dc4c  ("Boot splash: \"deep space mesh\" instead of the mesh map, no purple")

FILES
  splash-bg.gif        640x480, 30 fps, 360 frames, loop forever (2x nearest-neighbour)
  splash-bg.mp4        640x480, H.264, yuv420p, 30 fps, 12 s (2x nearest-neighbour)
  splash-bg-still.png  640x480 still, frame 121 (~4 s), 2x nearest-neighbour

COLOURS (source hex -> RGB565 -> rendered RGB888)
  sky          #0a1020  (rendered #081021 after 5/6/5 quantisation; within +/-2/channel)
  star         #ffffff  (white, dimmed only by its own twinkle)
  trail/head   #22d3ee  (cyan, rendered #21d3ef)
  ring         #f59e0b  (warm amber, rendered #f79e08)
  node halo    #22d3ee at alpha 38/255 over the sky
  No purple anywhere (removed in S541 round T).

RE-RENDER (one command)
  /home/slofi/src/l2-om-lite/tools/splash_render/render.sh
  or, from the repo root:
  tools/splash_render/render.sh
  Optional output directory: tools/splash_render/render.sh /path/to/output
  The script compiles the host renderer against the CURRENT src/ headers, writes 360 PPM
  frames to a temp dir, then builds the GIF, MP4 and PNG. It needs g++ (C++17) and ffmpeg.
  Exit status is non-zero on any failure. The shooting-star RNG seed is fixed
  (kStarfieldSeed = 0x541B7E11) so a re-render is identical.
EOF

echo "done:"
ls -l "$OUT/splash-bg.gif" "$OUT/splash-bg.mp4" "$OUT/splash-bg-still.png" "$OUT/README.txt"
