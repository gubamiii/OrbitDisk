#!/bin/sh
# Build the one regular Apple Silicon app using the installed Apple SDK.
set -eu
[ "$(uname -s)" = Darwin ] || { echo 'Для этой сборки нужна macOS с Command Line Tools.' >&2; exit 1; }
src=$(cd -P "$(dirname "$0")" && pwd -P)
cd "$src"
/bin/mkdir -p "$src/../artifacts"
work=$(/usr/bin/mktemp -d "$src/../artifacts/OrbitDisk-arm64.XXXXXXXX")
app="$work/OrbitDisk.app"
res="$app/Contents/Resources"
bin="$app/Contents/MacOS/OrbitDisk"
archive="$work/OrbitDisk-macOS-Apple-Silicon.zip"
/bin/mkdir -p "$app/Contents/MacOS" "$res/Fonts"
/bin/cp Info.plist "$app/Contents/Info.plist"
/bin/cp ../LICENSE OrbitDisk.icns "$res/"
for name in Play-Regular.ttf Play-Bold.ttf Tektur.ttf OFL-Play.txt OFL-Tektur.txt; do
    /bin/cp "../Fonts/$name" "$res/Fonts/"
done
/usr/bin/plutil -lint "$app/Contents/Info.plist"
version=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' Info.plist)
/usr/bin/grep -Fq "version=\"$version\"" ../shared/Release.hpp || {
    echo "Bundle and in-app versions differ." >&2
    exit 1
}
/usr/bin/xcrun --sdk macosx clang++ -arch arm64 -std=c++17 -mmacosx-version-min=11.0 \
    -O3 -DNDEBUG -Wall -Wextra -fobjc-arc -fblocks -Wl,-dead_strip \
    App.mm CocoaPaint.mm ../shared/Interface.cpp ../shared/Graphics.cpp ../shared/Layout.cpp ../shared/Engine.cpp ../shared/Search.cpp ../shared/Scan.cpp Darwin.cpp \
    -framework QuartzCore -framework AppKit -framework Foundation -framework CoreGraphics -framework CoreFoundation \
    -o "$bin"
[ "$(/usr/bin/lipo -archs "$bin")" = arm64 ]
/usr/bin/codesign --force --sign - --timestamp=none "$app"
/usr/bin/codesign --verify --deep --strict --verbose=2 "$app"
/usr/bin/python3 -B package.py "$app" "$archive"
/usr/bin/shasum -a 256 "$archive"
printf 'Готово  %s\n' "$archive"
