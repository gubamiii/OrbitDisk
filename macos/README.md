# OrbitDisk for macOS

[Download and installation](../README.md#macos) · [Keyboard shortcuts](../README.md#shortcuts) · [Windows build](../windows/README.md)

## Build

Use an Apple Silicon Mac with Xcode or Command Line Tools, the macOS 14 SDK or newer and Python 3.9 or later. The packaged app targets macOS 11 and later. From the repository root, run

```sh
sh macos/build.sh
```

The script creates a fresh folder under `artifacts` containing an ad hoc signed `OrbitDisk.app` and a ZIP. It checks the arm64 architecture, signature, resources and archive permissions. For interactive development, open [OrbitDisk.xcodeproj](OrbitDisk.xcodeproj), select the OrbitDisk scheme and press **⌘R**. Keep the repository layout intact so Xcode can find `shared`, `Fonts` and `LICENSE`.

| Area | Source |
| --- | --- |
| Window, menus, input and Finder | [App.mm](App.mm) |
| Drawing and Core Animation | [CocoaPaint.mm](CocoaPaint.mm), [Graphics.cpp](../shared/Graphics.cpp), [Chart.hpp](../shared/Chart.hpp) |
| Layout, hit targets, navigation and scan timing | [Layout.cpp](../shared/Layout.cpp), [Interface.cpp](../shared/Interface.cpp), [Interface.hpp](../shared/Interface.hpp) |
| File metadata and directory traversal | [Darwin.cpp](Darwin.cpp), [Bulk.hpp](Bulk.hpp), [Scan.cpp](../shared/Scan.cpp) |
| Disk usage, sorting and search | [Engine.cpp](../shared/Engine.cpp), [Search.cpp](../shared/Search.cpp) |
| Update checks | [Updates.hpp](Updates.hpp), [Release.hpp](../shared/Release.hpp) |

## Test

Run the engine and interface tests, then test the latest app in a logged-in macOS desktop session.

```sh
sh macos/tests/run.sh
build=$(ls -dt artifacts/OrbitDisk-arm64.* | head -n 1)
sh macos/test-on-mac.sh "$build/OrbitDisk.app"
python3 -B macos/tests/PackageTests.py "$build/OrbitDisk-macOS-Apple-Silicon.zip"
```

Tests cover metadata parsing, parallel traversal, hard links, Unicode names, search, sorting, cancellation, navigation, animation, update handling and hit targets. The app test creates its own temporary directory, compares the bulk and reference scans, verifies the fonts and renders the interface.

Use `OrbitDisk.app/Contents/MacOS/OrbitDisk --self-test` followed by an absolute path to benchmark a local test folder. This mode renders static screens. To test the live GitHub endpoint separately, run `"$build/OrbitDisk.app/Contents/MacOS/OrbitDisk" --check-update`. The app menu also has a check for updates command.

## Package a DMG

```sh
python3 -m venv .venv
.venv/bin/python -m pip install dmgbuild==1.6.5
.venv/bin/python -B packaging/dmg.py "$build/OrbitDisk.app"
```

The [packager](../packaging/dmg.py) verifies the app, copies it to a clean staging directory, renders the [Finder background](../packaging/Background.swift) at two resolutions and writes the image and SHA-256 file under `release`. Use `--out` to choose a new destination for another build. Mount the image and run `test-on-mac.sh` on its app before distribution.

## What the map includes

- On a split system volume, OrbitDisk scans `/System/Volumes/Data` once. You can also scan an external volume or one folder.
- Directory enumeration reads metadata. It skips symbolic links, volume boundaries, unavailable cloud items and some special files. Multiple names for the same file count once toward space totals when file IDs are available. The scan report lists omissions and errors.
- Moving from the map to Finder triggers another volume and file ID check. Files, applications and other packages are selected in the containing folder.
- Logical size measures the main data stream. Allocated space measures the storage reported by the file system. Units use powers of 1024. Shared APFS blocks, snapshots and protected directories can make totals differ from Finder.
- Scanning, sorting and search run in the background. Cancelling a scan or reaching its memory budget preserves the previous map. A successful scan replaces the in-memory map.
