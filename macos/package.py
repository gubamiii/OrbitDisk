"""Package a signed .app as one Finder-compatible archive from any host."""
import hashlib
from pathlib import Path
import stat
import sys
import zipfile

from verify import verify


def package(source,output):
    verify(source)
    if source.name!="OrbitDisk.app":
        raise ValueError("Bundle name must be OrbitDisk.app")
    output.parent.mkdir(exist_ok=True,parents=True)
    temp=output.with_suffix(".tmp.zip")
    with zipfile.ZipFile(temp,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for path in [source,*sorted(source.rglob("*"))]:
            if path.is_symlink():
                raise ValueError("No symlinks in application bundle")
            rel=path.relative_to(source.parent).as_posix()
            directory=path.is_dir()
            mode=(stat.S_IFDIR|0o755) if directory else (stat.S_IFREG|
                (0o755 if rel=="OrbitDisk.app/Contents/MacOS/OrbitDisk" else 0o644))
            info=zipfile.ZipInfo(rel+("/" if directory else ""),(2026,1,1,0,0,0))
            info.create_system=3
            info.external_attr=(mode<<16)|(16 if directory else 0)
            z.writestr(info,b"" if directory else path.read_bytes(),
                       compress_type=zipfile.ZIP_STORED if directory else zipfile.ZIP_DEFLATED,compresslevel=9)
    verify(temp)
    temp.replace(output)
    print(f"{output.name}   {output.stat().st_size} bytes   SHA256 {hashlib.sha256(output.read_bytes()).hexdigest()}")

if __name__=="__main__":
    package(Path(sys.argv[1]),Path(sys.argv[2]))
