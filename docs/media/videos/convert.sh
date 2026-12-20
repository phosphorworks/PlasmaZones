#!/bin/bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Make the animated WebP images of the README from screen recordings.
#   ./convert.sh plasmazones-snapping.mp4 plasmazones-tiling.mp4 plasmazones-scrolling.mp4
# Each input gives one file next to this script, with the "plasmazones-" prefix
# removed from its name: snapping.webp, tiling.webp and scrolling.webp.
#
# The sources are 1280x720 recordings at 30 frames per second, made in a private
# headless KWin session with a demo user. The README images use the defaults:
# 960 pixels wide, 20 frames per second, lossy WebP at quality 80, no metadata.
# GitHub shows an animated WebP inline in an <img> element. An animated GIF of
# the same size and frame rate was 4 to 6 times larger, with visible banding.
set -euo pipefail

FPS="${FPS:-20}"
WIDTH="${WIDTH:-960}"
QUALITY="${QUALITY:-80}"

[ "$#" -gt 0 ] || { echo "usage: $0 RECORDING.mp4..." >&2; exit 2; }

for INPUT in "$@"; do
    NAME="$(basename "${INPUT%.*}")"
    OUTPUT="$(dirname "$0")/${NAME#plasmazones-}.webp"
    ffmpeg -y -i "${INPUT}" -map_metadata -1 \
        -vf "fps=${FPS},scale=${WIDTH}:-2:flags=lanczos" \
        -c:v libwebp_anim -lossless 0 -quality "${QUALITY}" -compression_level 6 -loop 0 \
        "${OUTPUT}"
    ls -lh "${OUTPUT}"
done
