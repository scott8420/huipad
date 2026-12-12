#!/usr/bin/env bash
# Huipad build. Deps (Ubuntu/Debian): libgtkmm-4.0-dev libspdlog-dev cmake g++.
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"
cmake -B build
cmake --build build -- -j"$(nproc)"
echo ""
echo "Built: ./build/huipad  ./build/huipadd  ./build/huipad_selftest"
echo "Smoke: ./build/huipad_selftest"
