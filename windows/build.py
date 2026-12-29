"""Build the portable x64 app with LLVM-MinGW on Windows, macOS or Linux."""
import argparse
import concurrent.futures
import hashlib
import pathlib
import re
import shutil
import struct
import subprocess
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
TARGET = "x86_64-w64-mingw32-"


def icon(destination):
    """Reuse the original icon's PNG frames without scaling or re-encoding."""
    data = (ROOT / "macos/OrbitDisk.icns").read_bytes()
    images = {}
    i = 8
    while i < len(data):
        size = struct.unpack_from(">I", data, i+4)[0]
        if not 8 < size <= len(data)-i:
            raise ValueError("Invalid ICNS block")
        frame = data[i+8:i+size]
        if frame.startswith(b"\x89PNG\r\n\x1a\n"):
            w, h = struct.unpack_from(">II", frame, 16)
            if w == h and w <= 256:
                images[w] = frame
        i += size
    if not {16, 32, 64, 128, 256} <= images.keys():
        raise ValueError("Incomplete icon set")
    offset = 6+16*len(images)
    with destination.open("wb") as stream:
        stream.write(struct.pack("<HHH", 0, 1, len(images)))
        for w, frame in sorted(images.items()):
            stream.write(struct.pack("<BBBBHHII", w % 256, w % 256, 0, 0, 1, 32, len(frame), offset))
            offset += len(frame)
        for _, frame in sorted(images.items()):
            stream.write(frame)


def build(out, toolchain, test):
    def tool(name):
        binary = TARGET+name
        path = shutil.which(str(toolchain / binary) if toolchain else binary)
        if not path:
            raise SystemExit(f"Cannot find {binary}. Pass --bin with the LLVM-MinGW bin directory.")
        return path

    version = re.search(r'version="(\d+\.\d+\.\d+)"', (ROOT / "shared/Release.hpp").read_text(encoding="utf-8")).group(1)
    out.mkdir(parents=True, exist_ok=True)
    name = "OrbitDisk-tests.exe" if test else "OrbitDisk-Windows-x64.exe"
    compiler = tool("clang++")
    with tempfile.TemporaryDirectory(dir=out) as folder:
        temp = pathlib.Path(folder)
        icon(temp / "OrbitDisk.ico")
        (temp / "Version.h").write_text(f'#define ORBIT_VERSION "{version}"\n'
                                        f'#define ORBIT_FILE_VERSION {version.replace(".", ",")},0\n')
        resource = temp / "OrbitDisk.res"
        subprocess.run([tool("windres"), "-I", temp, "-O", "coff", "OrbitDisk.rc", resource],
                       cwd=HERE, check=True)
        flags = ["-std=c++17", "-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00", "-DUNICODE", "-D_UNICODE",
                 "-Wall", "-Wextra", "-O3", "-ffunction-sections", "-fdata-sections", "-fstack-protector-strong",
                 "-ffile-prefix-map="+str(ROOT)+"=.", "-DORBIT_TEST" if test else "-DNDEBUG"]
        sources = ["App", "Explorer", "Files", "Paint", "Renderer", "Updates"]
        sources += ["../shared/"+f for f in ("Engine", "Graphics", "Interface", "Layout", "Scan", "Search")]

        def compile_one(source):
            obj = temp / (pathlib.Path(source).name+".o")
            subprocess.run([compiler, *flags, "-c", source+".cpp", "-o", obj], cwd=HERE, check=True)
            return obj

        with concurrent.futures.ThreadPoolExecutor(max_workers=5) as pool:
            objects = list(pool.map(compile_one, sources))
        libs = ["d2d1", "dwrite", "dcomp", "d3d11", "dxgi", "dwmapi", "comctl32", "gdi32", "shell32",
                "ole32", "oleaut32", "uuid", "winhttp", "runtimeobject", "normaliz", "windowscodecs"]
        subprocess.run([compiler, "-municode", "-mwindows", "-static", "-s",
                        "-Wl,--gc-sections,--no-insert-timestamp,--dynamicbase,--nxcompat,--high-entropy-va",
                        *objects, resource, *["-l"+s for s in libs], "-o", temp / name], cwd=HERE, check=True)
        path = out / name
        (temp / name).replace(path)
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        path.with_suffix(".exe.sha256").write_bytes(f"{digest}  {name}\n".encode())
        print(f"{name} {version}  {path.stat().st_size} bytes  SHA-256 {digest}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "artifacts/windows")
    parser.add_argument("--bin", type=pathlib.Path, help="LLVM-MinGW bin directory")
    parser.add_argument("--test", action="store_true", help="Build the Windows integration tests instead")
    args = parser.parse_args()
    build(args.out.resolve(), args.bin.resolve() if args.bin else None, args.test)
