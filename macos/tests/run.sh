#!/bin/sh
# Assertions must remain enabled in both optimized test binaries.
set -eu
cd "$(dirname "$0")/.."
temp=$(/usr/bin/mktemp -d "${TMPDIR:-/tmp}/orbit-tests.XXXXXXXX")
trap 'rm -f "$temp/engine" "$temp/views"; rmdir "$temp"' EXIT
xcrun clang++ -O3 -std=c++17 tests/Views.cpp Engine.cpp Search.cpp Interface.cpp Graphics.cpp Layout.cpp -o "$temp/views"
"$temp/views"
xcrun clang++ -O3 -std=c++17 -fobjc-arc tests/EngineTests.cpp Scan.cpp Engine.cpp Search.cpp \
    CocoaPaint.mm Interface.cpp Graphics.cpp Layout.cpp Darwin.cpp -framework AppKit \
    -framework Foundation -framework CoreGraphics -framework CoreFoundation -framework QuartzCore -o "$temp/engine"
"$temp/engine"
