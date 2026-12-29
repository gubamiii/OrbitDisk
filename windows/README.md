# OrbitDisk for Windows

[Download and installation](../README.md#windows) · [Keyboard shortcuts](../README.md#shortcuts) · [macOS build](../macos/README.md)

OrbitDisk is a portable x64 desktop application for Windows 10 (22H2) and Windows 11. The EXE contains the app icon, Play and Tektur fonts and the corresponding licenses. It uses Windows system libraries and runs with the current user’s permissions.

## Build

Use Python 3.9 or later and the UCRT edition of [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215). Download the toolchain for the machine doing the build. The target is always `x86_64-w64-mingw32`. The compiler, resource compiler and linker can run on Windows, macOS or Linux.

Run these commands from the repository root with the toolchain’s `bin` folder on `PATH`. Alternatively, pass `--bin` followed by the path to that folder on each invocation.

```sh
python3 windows/build.py
python3 windows/build.py --test
```

On Windows, `py -3` can replace `python3`. The output folder defaults to `artifacts/windows`. The release executable is `OrbitDisk-Windows-x64.exe`. Only distribute that file and its `.sha256` checksum. The separate `OrbitDisk-tests.exe` contains sample data and image capture code for integration tests.

## Test on Windows

Run both builds first. In a Windows desktop session with PowerShell 7 and an NTFS temporary directory, run

```powershell
pwsh -File windows/tests/verify.ps1
```

The [test script](tests/verify.ps1) creates temporary trees for the bulk and reference scanners, checks hard links and junctions, launches the release window and exercises the interface. It writes sample screens under `artifacts/windows/screens`. On a GitHub Actions desktop, it also exercises File Explorer with a temporary folder and a Cyrillic file name.

The release EXE accepts `--self-test` followed by an absolute local folder path to compare scanner totals and timings. Use `--check-update` for a separate, live check of the GitHub release endpoint. These switches are for diagnostics. Launching the app normally starts at the drive list.

## Implementation

- [App.cpp](App.cpp) handles the window, keyboard, drag and drop, search input, clipboard, folder picker and File Explorer. Before opening or selecting an item, OrbitDisk checks its volume, type and file ID again. [Explorer.cpp](Explorer.cpp) selects the item in an existing Explorer view when possible and uses the system Explorer’s `/select` option to open a new location.
- [Files.cpp](Files.cpp) reads directory entries in batches. It falls back to per-item metadata where the file system lacks the required data. Local fixed and removable drives are supported. Reparse points, offline files and network paths are excluded.
- [Renderer.cpp](Renderer.cpp) and [Paint.cpp](Paint.cpp) use Direct3D 11, Direct2D, DirectWrite and DirectComposition. The scan animation follows the same timing curve as Core Animation on macOS. A drawing fallback covers systems where the composition layer is unavailable.
- The [shared C++ core](../shared) owns the map, colors, layout, animation timing, search, navigation, sorting, scan scheduling and release selection. [Updates.cpp](Updates.cpp) uses WinHTTP and the Windows JSON API. **F6** or the version button starts an update check.
