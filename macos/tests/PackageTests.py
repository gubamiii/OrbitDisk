"""Negative checks for a locally generated release. Only modifies in-memory copies."""
import io
from pathlib import Path
import stat
import sys
import zipfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from verify import verify, verify_bundle

path=Path(sys.argv[1])
verify(path)
with zipfile.ZipFile(path) as archive:
    prefix="OrbitDisk.app/Contents/"
    files={e.filename[len(prefix):]:archive.read(e) for e in archive.infolist() if not e.is_dir()}

def reject(values,reason):
    try:
        verify_bundle(values)
    except ValueError as exc:
        if reason in str(exc):
            return
        raise
    raise AssertionError("Expected failure for "+reason)

for name,body in files.items():
    if name.startswith("Resources/"):
        reject({**files,name:body[:-1]+bytes([body[-1]^1])},"hash mismatch")
    elif name.startswith("MacOS/"):
        pos=16384
        reject({**files,name:body[:pos]+bytes([body[pos]^1])+body[pos+1:]},"Bad signed page")
    else:
        reject({**files,name:body+b"\n"},"Bad special slot")
reject({**files,"MacOS/unexpected":b""},"Unexpected files")
reject({k:v for k,v in files.items() if not k.endswith("Play-Regular.ttf")},"Unexpected files")

class MemoryArchive(io.BytesIO):
    def is_dir(self):
        return False

for mode in [stat.S_IFLNK|0o755,stat.S_IFREG|0o644,stat.S_IFREG|0o777]:
    stream=MemoryArchive()
    with zipfile.ZipFile(path) as src,zipfile.ZipFile(stream,"w") as out:
        for e in src.infolist():
            content=src.read(e)
            if e.filename==prefix+"MacOS/OrbitDisk":
                e.external_attr=mode<<16
            out.writestr(e,content)
    stream.seek(0)
    try:
        verify(stream)
    except ValueError as exc:
        assert "permissions" in str(exc) or "Unix modes" in str(exc)
    else:
        raise AssertionError("Insecure permissions accepted")
print("PASS modified executable, Info.plist, resource seals, seven resources, missing/extra files and ZIP permissions")
