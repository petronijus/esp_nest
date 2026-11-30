#!/usr/bin/env bash
# Assembles one recording of the renderer into a looping GIF.
#
#   make-gif.sh <frames.txt> <size px> <background> <ring colour> <out.gif>
#
# <frames.txt> holds "<delay in 1/100 s> <frame.ppm>" lines (render.c).
# GIF has no partial transparency, so the round panel is matted onto the
# page background instead (one GIF per GitHub theme, chosen by <picture>
# in the README): every frame is scaled, then covered by an overlay that is
# the background colour with an anti-aliased round hole and a thin ring.
set -euo pipefail

list=$1 size=$2 bg=$3 ring=$4 out=$5
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# The overlay is drawn 4x larger and scaled down: smooth hole and ring edges.
big=$((size * 4))
c=$(awk "BEGIN { print ($big - 1) / 2 }")
magick -size "${big}x${big}" "xc:$bg" \
    \( -size "${big}x${big}" xc:white -fill black -draw "circle $c,$c $c,2" \) \
    -alpha off -compose CopyOpacity -composite \
    -compose Over -fill none -stroke "$ring" -strokewidth 6 -draw "circle $c,$c $c,5" \
    -resize "${size}x${size}" "$work/overlay.png"

args=()
while read -r delay path; do
    args+=(-delay "$delay" "$path")
done < "$list"

magick "${args[@]}" -resize "${size}x${size}" \
    null: "$work/overlay.png" -compose Over -layers composite \
    -dither FloydSteinberg -layers OptimizePlus -loop 0 "$out"
