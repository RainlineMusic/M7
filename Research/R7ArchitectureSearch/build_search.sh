#!/usr/bin/env bash
set -euo pipefail

CXX="${CXX:-g++}"
FLAGS=(-std=c++17 -O3 -march=native -fopenmp -fPIC -shared)
"$CXX" "${FLAGS[@]}" ArchitectureEngineV2.cpp -o architecture-search-v2.so
"$CXX" "${FLAGS[@]}" ArchitectureEngineV3.cpp -o architecture-search-v3.so
"$CXX" "${FLAGS[@]}" ArchitectureEngineV4.cpp -o architecture-search-v4.so
printf 'Built V2, V3, and V4 search engines with OpenMP and compiler auto-vectorization.\n'
