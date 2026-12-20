#!/usr/bin/env sh
set -eu
DIR="$(cd "$(dirname "$0")" && pwd)"
QSB="/usr/lib/qt6/bin/qsb"
"$QSB" --glsl "100 es,120,150" --hlsl 50 --msl 12 \
    -o "$DIR/metaball.frag.qsb" \
    "$DIR/metaball.frag"
echo "Compiled $DIR/metaball.frag.qsb"
