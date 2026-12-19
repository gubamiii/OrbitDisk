"""Create the distributable from a verified OrbitDisk build on macOS."""
import argparse
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

from dmgbuild import build_dmg
from ds_store import DSStore
from mac_alias import bookmark

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "macos"))
from verify import verify


def check_app(app):
    verify(app)
    subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", app], check=True)


def finder_layout():
    """Keep the background bookmark local to the removable image.

    The default bookmark describes an internal drive. On recent macOS that
    causes Finder to resolve the relative path against the startup volume.
    A native host bookmark would also include the builder's home directory.
    """
    volume = None

    def update(event):
        nonlocal volume
        if event.get("command") == "hdiutil::attach" and event["type"] == "command::finished":
            volume = next(Path(e["mount-point"]) for e in event["output"]["system-entities"]
                          if "mount-point" in e)
        if event.get("operation") != "dsstore::create" or event["type"] != "operation::finished":
            return
        flags = (bookmark.kCFURLVolumeIsLocal | bookmark.kCFURLVolumeIsReadOnly |
                 bookmark.kCFURLVolumeIsEjectable | bookmark.kCFURLVolumeIsRemovable |
                 bookmark.kCFURLVolumeIsDiskImage | bookmark.kCFURLVolumeSupportsPersistentIDs)
        known = 0x13EF | bookmark.kCFURLVolumeSupportsPersistentIDs
        with DSStore.open(str(volume / ".DS_Store"), "r+") as layout:
            image = layout["."]["pBBk"]
            toc = image.tocs[0][1]
            toc[bookmark.kBookmarkVolumeProperties] = bookmark.Data(struct.pack("<QQQ", flags, known, known))
            layout["."]["pBBk"] = image
    return update


def package(source, destination):
    check_app(source)
    destination.parent.mkdir(exist_ok=True, parents=True)
    checksum = destination.with_suffix(".dmg.sha256")
    if destination.exists() or checksum.exists():
        raise FileExistsError("Choose an empty output directory")
    with tempfile.TemporaryDirectory() as temp_dir:
        temp = Path(temp_dir)
        app = temp / "OrbitDisk.app"
        # Copy only the signed payload. Finder metadata, build logs and
        # attributes from the source checkout stay on the build machine.
        for item in (source / "Contents").rglob("*"):
            if item.is_file():
                dest = app / item.relative_to(source)
                dest.parent.mkdir(parents=True, exist_ok=True)
                with item.open("rb") as src, dest.open("wb") as target:
                    shutil.copyfileobj(src, target)
                dest.chmod(0o755 if dest == app / "Contents/MacOS/OrbitDisk" else 0o644)
        check_app(app)
        subprocess.run(["/usr/bin/xcrun", "swift", ROOT / "packaging/Background.swift",
                        ROOT, temp], check=True)
        build_dmg(str(destination), "OrbitDisk", callback=finder_layout(), settings={
            "format": "UDZO", "compression_level": 9, "filesystem": "HFS+",
            "files": [str(app)], "symlinks": {"Applications": "/Applications"},
            "icon": str(app / "Contents/Resources/OrbitDisk.icns"),
            "background": str(temp / "orbit.png"),
            "window_rect": ((180, 130), (704, 524)),
            "icon_locations": {"OrbitDisk.app": (188, 200), "Applications": (516, 200)},
            "icon_size": 112, "text_size": 14,
        })
    subprocess.run(["/usr/bin/hdiutil", "verify", "-quiet", destination], check=True)
    digest = hashlib.sha256(destination.read_bytes()).hexdigest()
    checksum.write_text(f"{digest}  {destination.name}\n")
    print(checksum.read_text().strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("--out", type=Path, default=ROOT / "release")
    args = parser.parse_args()
    package(args.app.resolve(), args.out.resolve() / "OrbitDisk-macOS-Apple-Silicon.dmg")
