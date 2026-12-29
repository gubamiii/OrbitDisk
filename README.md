# OrbitDisk

Find out what takes up space on a Mac or Windows PC. Drop a folder into OrbitDisk, explore its contents as a radial map, then jump to a file in Finder or File Explorer. Scans run locally and leave your files untouched.

| Download | Requirements |
| --- | --- |
| **[macOS · DMG](https://github.com/gubamiii/OrbitDisk/releases/latest/download/OrbitDisk-macOS-Apple-Silicon.dmg)** | Apple Silicon, macOS 11 or later |
| **[Windows · portable EXE](https://github.com/gubamiii/OrbitDisk/releases/latest/download/OrbitDisk-Windows-x64.exe)** | Windows 10 (22H2) or Windows 11, x64 |

[All releases and SHA-256 files](https://github.com/gubamiii/OrbitDisk/releases) · [Build for macOS](macos/README.md) · [Build for Windows](windows/README.md)

The interface is in Russian on both platforms. Screenshots use sample folders and sizes.

![OrbitDisk on macOS with a radial map, a folder list and the version button in the bottom right](docs/map.png)

## Installation

### macOS

1. Download the DMG from this repository and open it.
2. Drag **OrbitDisk** onto **Applications**, then eject the disk image.
3. Open OrbitDisk from Applications.

The app has an ad hoc signature and has not been notarized by Apple. If macOS cannot verify the developer, [check the download](#verify-a-download) first. If you trust this copy, try opening it once, then go to **System Settings → Privacy & Security**. Find the message for OrbitDisk and choose **Open Anyway**. [Apple’s guide to opening downloaded apps](https://support.apple.com/en-us/102445)

### Windows

1. Download the EXE from this repository. Save it where you want to keep OrbitDisk.
2. [Check the download](#verify-a-download), then double-click **OrbitDisk-Windows-x64.exe**. No installer or administrator access is required.

The EXE is unsigned. Windows may show an unknown publisher or [SmartScreen warning](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation). Keep system protection enabled. Stop if your system detects malware, the file is damaged, or a checksum differs.

### Verify a download

Save the app download and its matching `.sha256` file from the [same release](https://github.com/gubamiii/OrbitDisk/releases/latest) in one folder. A match confirms that the file agrees with the published checksum. It does not verify the publisher’s identity.

<details>
<summary>macOS · Terminal</summary>

In the download folder, run

```sh
shasum -a 256 -c OrbitDisk-macOS-Apple-Silicon.dmg.sha256
```

Look for `OK`.

</details>

<details>
<summary>Windows · PowerShell</summary>

Open PowerShell in the download folder and run

```powershell
$file = 'OrbitDisk-Windows-x64.exe'
$expected = (Get-Content -Raw "$file.sha256").Split(' ')[0]
(Get-FileHash $file -Algorithm SHA256).Hash -eq $expected
```

Look for `True`.

</details>

## Explore a disk

- Drop one local folder into the window or choose a drive and start a scan. The moving lines show that scanning is active. The map opens as soon as the scan finishes.
- Wider slices represent larger items. Select a folder slice or a folder name to explore it. Click the center of the map to go up one level.
- Click the **folder with an arrow** on a row to open the folder in Finder or File Explorer. For a file, the same button selects it without running it. The button next to the heading opens the current folder.
- Switch between allocated space and logical file size. Search and Largest Files show up to 500 of the largest matches in the current branch.
- Press **Esc** to stop a scan and keep the previous map. Both versions respect the system animation preference.

![OrbitDisk on Windows with drive usage, quick folders and the update button](docs/windows.png)

<details>
<summary>More screenshots</summary>

![The macOS start screen](docs/home.png)
![The Windows scan in progress](docs/windows-scan.png)
![The same sample map on Windows](docs/windows-map.png)

</details>

## Updates

Click the **version and circular arrow in the bottom-right corner**. OrbitDisk checks the latest stable [GitHub release](https://github.com/gubamiii/OrbitDisk/releases/latest). If a newer build is available for your platform, click the download button to open it in your browser. Quit OrbitDisk and replace the old app in Applications or the portable EXE. Installation stays under your control.

## Shortcuts

| Action | macOS | Windows |
| --- | --- | --- |
| Choose a folder | ⌘O | Ctrl+O |
| Refresh drives or rescan | ⌘R | Ctrl+R or F5 |
| Show drives | ⌘D | Ctrl+D |
| Go up | Delete (⌫) | Backspace or Alt+↑ |
| Back or forward | ⌘[ or ⌘] | Alt+← or Alt+→ |
| Contents or Largest Files | ⌘1 or ⌘2 | Ctrl+1 or Ctrl+2 |
| Search by name | ⌘F | Ctrl+F |
| Show details | Space or ⌘I | Space or Ctrl+I |
| Select in the parent folder | ⌘ + click | Ctrl + click |
| Copy a path | ⌘C | Ctrl+C |
| Stop scanning or dismiss a panel | Esc | Esc |

## Privacy and disk usage

OrbitDisk reads names and metadata. It keeps the map in memory and has no delete or move commands. The update check contacts GitHub only when requested. It sends no file names, paths, or scan results.

The scanner skips inaccessible locations, symbolic links, Windows junctions and offline placeholders. Check the scan report for skipped entries. Hard links with matching file IDs count once toward space totals. Snapshots, shared blocks, compression and protected folders can make totals differ from the operating system’s figures. The amount of space you can reclaim may differ from the size of a slice.

## License

OrbitDisk is released under the [MIT License](LICENSE). The bundled [Play](Fonts/OFL-Play.txt) and [Tektur](Fonts/OFL-Tektur.txt) fonts are distributed under the SIL Open Font License.
