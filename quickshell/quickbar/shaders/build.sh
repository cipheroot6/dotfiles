#!/usr/bin/env sh
set -eu
DIR="$(cd "$(dirname "$0")" && pwd)"
QSB="/usr/lib/qt6/bin/qsb"
"$QSB" --glsl "100 es,120,150" --hlsl 50 --msl 12 \
    -o "$DIR/metaball.frag.qsb" \
    "$DIR/metaball.frag"
echo "Compiled $DIR/metaball.frag.qsb"
"$QSB" --glsl "100 es,120,150" --hlsl 50 --msl 12 \
    -o "$DIR/liquid_plasma.frag.qsb" \
    "$DIR/liquid_plasma.frag"
echo "Compiled $DIR/liquid_plasma.frag.qsb"
"$QSB" --glsl "100 es,120,150" --hlsl 50 --msl 12 \
    -o "$DIR/blackhole.frag.qsb" \
    "$DIR/blackhole.frag"
echo "Compiled $DIR/blackhole.frag.qsb"
"$QSB" --glsl "100 es,120,150" --hlsl 50 --msl 12 \
    -o "$DIR/audio_wave_border.frag.qsb" \
    "$DIR/audio_wave_border.frag"
echo "Compiled $DIR/audio_wave_border.frag.qsb"
