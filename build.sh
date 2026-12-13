#!/usr/bin/env bash
# Huipad build. Deps (Ubuntu/Debian): libgtkmm-4.0-dev libspdlog-dev cmake g++.
#
# Clean when the sources change (s012, Scott): a new session zip unzipped over
# the tree keeps the files' times from the zip, so make can think an old
# build/ is up to date and keep old code. build/.source holds a hash of every
# source file; when it differs, build/ is removed and built from scratch.
# HUIPAD_CLEAN=1 ./build.sh forces it.
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"
src_hash() {
    find CMakeLists.txt src include resources data tools -type f 2>/dev/null \
        | LC_ALL=C sort | xargs sha256sum | sha256sum | cut -c1-16
}
want="$(src_hash)"
have="$(cat build/.source 2>/dev/null || true)"
if [ -d build ] && { [ "$want" != "$have" ] || [ "${HUIPAD_CLEAN:-0}" = 1 ]; }; then
    echo "Sources changed since the last build: building from scratch."
    rm -rf build
fi
cmake -B build
cmake --build build -- -j"$(nproc)"
echo "$want" > build/.source
tag="$(sed -n 's/^set(HUIPAD_SESSION "\(.*\)")/\1/p' CMakeLists.txt)"
echo ""
echo "Built ${tag:-huipad}: ./build/huipad  ./build/huipadd  ./build/huipad_selftest"
echo "Smoke: ./build/huipad_selftest"
