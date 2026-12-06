#!/usr/bin/env bash
set -euo pipefail
JUCE="$(realpath "${1:?JUCE checkout path}")"
DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${2:-$DIR/build-headless}"
mkdir -p "$BUILD"
FLAGS=(-std=c++17 -O2 -DNDEBUG -pthread -I"$JUCE/modules" -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_STANDALONE_APPLICATION=1 -DJUCE_USE_CURL=0 -DJUCE_WEB_BROWSER=0 -DJUCE_USE_FLAC=0 -DJUCE_USE_OGGVORBIS=0 -DJUCE_USE_MP3AUDIOFORMAT=0)
mods=(juce_core juce_events juce_audio_basics juce_audio_formats juce_dsp)
for m in "${mods[@]}"; do
  if [ ! -f "$BUILD/$m.o" ]; then g++ "${FLAGS[@]}" -c "$JUCE/modules/$m/$m.cpp" -o "$BUILD/$m.o" & fi
done
wait
# JUCE 8 core compilation-time helper is a separate TU.
if [ -f "$JUCE/modules/juce_core/juce_core_CompilationTime.cpp" ]; then
 g++ "${FLAGS[@]}" -c "$JUCE/modules/juce_core/juce_core_CompilationTime.cpp" -o "$BUILD/juce_core_CompilationTime.o"
fi
g++ "${FLAGS[@]}" "$DIR/Source/Model.cpp" "$DIR/Source/Engine.cpp" "$DIR/Tests/CoreTests.cpp" "$BUILD"/*.o -ldl -lrt -o "$BUILD/R7CoreTests"
"$BUILD/R7CoreTests" "$DIR/Bank"
