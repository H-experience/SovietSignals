#!/bin/sh
# Stress test of the signal engine on Linux, no game needed.
cd "$(dirname "$0")/.." && mkdir -p build && g++ -std=c++17 -O2 -g ${SAN:+-fsanitize=address,undefined -fno-sanitize-recover} -o build/sim$SAN tests/sim.cpp src/engine.cpp && ASAN_OPTIONS=detect_leaks=0 ./build/sim$SAN
