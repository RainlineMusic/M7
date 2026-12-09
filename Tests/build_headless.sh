#!/usr/bin/env bash
set -euo pipefail
DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${1:-$DIR/build-algorithmic}"
mkdir -p "$BUILD"
CXX="${CXX:-c++}"
"$CXX" -std=c++17 -O3 -DNDEBUG -Wall -Wextra "$DIR/Source/Engine.cpp" "$DIR/Source/ModalLate.cpp" "$DIR/Tests/CoreTests.cpp" -o "$BUILD/R7CoreTests"
"$CXX" -std=c++17 -O3 -DNDEBUG "$DIR/Source/Engine.cpp" "$DIR/Source/ModalLate.cpp" "$DIR/Tests/Render.cpp" -o "$BUILD/R7Render"
"$BUILD/R7CoreTests"
