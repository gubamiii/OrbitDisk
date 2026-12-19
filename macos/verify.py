"""Independent offline check of the Apple silicon bundle and zip (Python 3.9+).
This validates the ad-hoc code directory, not Apple trust or notarization.
"""
import hashlib
import pathlib
import plistlib
import stat
import struct
import sys
import zipfile


def require(ok, message):
    if not ok:
        raise ValueError(message)


def verify_bundle(files):
    info = files["Info.plist"]
    meta = plistlib.loads(info)
    require(meta["CFBundlePackageType"] == "APPL" and meta["CFBundleExecutable"] == "OrbitDisk",
            "Wrong app or executable")
    require(meta["CFBundleIdentifier"] == "app.orbitdisk.mac" and meta["CFBundleName"] == "OrbitDisk"
            and meta["LSArchitecturePriority"] == ["arm64"] and meta["ATSApplicationFontsPath"] == "Fonts/",
            "Expected regular Apple Silicon build")
    resources = files["_CodeSignature/CodeResources"]
    seals = plistlib.loads(resources)
    extras = {"Info.plist", "_CodeSignature/CodeResources", "MacOS/OrbitDisk"}
    expected = {"Resources/OrbitDisk.icns","Resources/LICENSE"} | {"Resources/Fonts/" + f for f in
        ["OFL-Play.txt", "OFL-Tektur.txt", "Play-Bold.ttf", "Play-Regular.ttf", "Tektur.ttf"]}
    require(set(files) == extras | expected, "Unexpected files or resources")
    require(set(seals["files2"]) == expected, "Resource inventory mismatch")
    for f in expected:
        require(hashlib.sha256(files[f]).digest() == seals["files2"][f]["hash2"], f+" hash mismatch")
        if f in seals.get("files", {}):
            require(hashlib.sha1(files[f]).digest() == seals["files"][f], f+" legacy hash mismatch")
    icon = files["Resources/" + meta["CFBundleIconFile"]]
    require(struct.unpack_from(">4sI", icon) == (b"icns", len(icon)), "Icon header")
    i = 8
    sizes = set()
    while i < len(icon):
        code, size = struct.unpack_from(">4sI", icon, i)
        require(8 < size <= len(icon)-i, "Icon block")
        if icon[i+8:i+16] == b"\x89PNG\r\n\x1a\n":
            width, height = struct.unpack_from(">II", icon, i+24)
            require(width == height, "Non-square icon")
            sizes.add(width)
        i += size
    require(i == len(icon) and {16,32,64,128,256,512,1024} <= sizes, "Missing icon size")
    exe = files["MacOS/OrbitDisk"]
    magic,cpu,subtype,kind,commands,total,flags,_ = struct.unpack_from("<8I", exe)
    require((magic,cpu,subtype,kind)==(0xfeedfacf,0x0100000c,0,2), "Expected a thin Mach-O arm64 executable")
    require(flags & 0x200000 and not (flags & 0x20000), "PIE or stack policy")
    u = lambda p: struct.unpack_from("<I", exe, p)[0]
    off = 32
    signature = None
    libraries,sections = [],set()
    entry, exectext, instructions = None,None,None
    os_version = 0
    syms = set()
    for _ in range(commands):
        cmd, n = struct.unpack_from("<II", exe, off)
        require(n>=8 and n%8==0 and off+n<=32+total, "Invalid load command")
        if cmd == 0x1d:
            signature = struct.unpack_from("<II", exe, off+8)
        elif cmd == 0x19:
            name = exe[off+8:off+24].rstrip(b"\0")
            addr,vm,fileoff,size,maxprot,prot,num,opts = struct.unpack_from("<QQQQIIII",exe,off+24)
            require(fileoff+size<=len(exe) and size<=vm and (prot & 6)!=6 and (maxprot & 6)!=6,
                    "Invalid segment protections")
            require(fileoff%16384==0 and addr%16384==0 and vm%16384==0 and n==72+num*80,
                    "Segment alignment or size")
            if name==b"__TEXT":
                exectext=(fileoff,fileoff+size)
                require(prot==5, "Code must be read/execute only")
            for j in range(num):
                p=off+72+j*80
                sec = exe[p:p+16].rstrip(b"\0")
                sections.add(sec)
                if sec==b"__text" and name==b"__TEXT":
                    start = u(p+48)
                    instructions = start, start+struct.unpack_from("<Q",exe,p+40)[0]
                if sec==b"__objc_imageinfo":
                    require(struct.unpack_from("<Q",exe,p+40)[0]==8,"Unexpected Objective-C image info")
        elif cmd == 0x80000028:
            entry=struct.unpack_from("<Q",exe,off+8)[0]
        elif cmd == 0x32:
            require(u(off+8)==1,"Not macOS")
            os_version=u(off+12)
        elif cmd in (0xc,0x80000018,0x8000001f,0x80000023):
            lib = exe[off+u(off+8):off+n].split(b"\0",1)[0].decode()
            require(lib.startswith(("/usr/lib/","/System/Library/Frameworks/")) and "/../" not in lib, "External dependency")
            libraries.append(lib.rsplit("/",1)[1])
        elif cmd == 2:
            sym,count,st,sz = struct.unpack_from("<4I",exe,off+8)
            for i in range(sym,sym+count*16,16):
                if exe[i+4]&0x0e == 0:
                    syms.add(exe[st+u(i):exe.index(b"\0", st+u(i))].decode())
        off += n
    require(off==32+total and signature and exectext and instructions and entry is not None
            and exectext[0]<=instructions[0]<=entry<instructions[1]<=exectext[1],"Mach-O structure")
    require({b"__objc_classlist",b"__objc_methname",b"__text"}<=sections,"Missing code or classes")
    require(os_version==0xb0000 and meta["LSMinimumSystemVersion"]=="11.0", "Minimum OS mismatch")
    required={"AppKit","Foundation","CoreGraphics","CoreFoundation","libSystem.B.dylib","libobjc.A.dylib"}
    require(required<=set(libraries)<=required|{"QuartzCore","libc++.1.dylib"},"Unexpected system links")
    require({"_getattrlistbulk","_fstatat","_openat","_setiopolicy_np"}<=syms,"Expected scanner missing")
    forbidden = {"_unlink","_unlinkat","_rmdir","_rename","_renameat","_chmod","_chown","_truncate","_remove",
                 "_posix_spawn","_system","_execve","_popen","_connect","_send","_sendto","_socket","_fork",
                 "_mkdir","_mkdirat","_symlink","_link","_copyfile","_creat","_pwrite","_write","_setxattr",
                 "_removexattr","_ftruncate","_fchmod","_chflags","_mount","_unmount","_getaddrinfo"}
    require(not {sym.split("$")[0] for sym in syms}&forbidden, "Unexpected destructive, process or networking API")
    start, size = signature
    require(start+size==len(exe), "Signature range")
    ident,length,nblobs=struct.unpack_from(">III",exe,start)
    require(ident==0xfade0cc0 and length<=size,"Invalid code signature superblob")
    slots={}
    for i in range(nblobs):
        k, offset = struct.unpack_from(">II",exe,start+12+i*8)
        magic,n=struct.unpack_from(">II",exe,start+offset)
        require(k not in slots and n>=8 and offset+n<=length, "Signature slot bounds")
        slots[k]=exe[start+offset:start+offset+n]
    cd=slots[0]
    tag,cdlen,version,flags,h,ident_off,special,pages,limit,dsize,method,platform,lg=struct.unpack_from(">9I4B",cd)
    require(tag==0xfade0c02 and flags&2 and dsize==32 and method==2 and special>=3, "Expected ad-hoc SHA-256")
    require(version>=0x20400 and struct.unpack_from(">QQQ",cd,64)==(0,exectext[1],1),
            "Executable segment in signature")
    require(set(slots)=={0,2,0x10000} and slots[0x10000]==struct.pack(">II",0xfade0b01,8),
            "Expected ad-hoc signature without certificate")
    require(limit==start and pages==(limit+(1<<lg)-1)>>lg and h+pages*dsize<=cdlen,"Invalid coverage")
    require(cd[ident_off:cd.index(b"\0",ident_off)].decode()==meta["CFBundleIdentifier"],"Identifier mismatch")
    for i in range(pages):
        block=exe[i<<lg:min((i+1)<<lg,limit)]
        require(hashlib.sha256(block).digest()==cd[h+i*dsize:h+(i+1)*dsize],f"Bad signed page {i}")
    for i, val in {1:info, 2:slots[2], 3:resources}.items():
        require(hashlib.sha256(val).digest()==cd[h-i*dsize:h-(i-1)*dsize],f"Bad special slot {i}")
    require(5 not in slots and 7 not in slots,"Unexpected custom entitlements")
    print(f"PASS arm64, macOS 11+, {len(libraries)} system libraries, {pages} signed pages, 3 special slots, {len(expected)} sealed resources")


def verify(path):
    if path.is_dir():
        root=path/"Contents"
        require(not path.is_symlink() and not any(p.is_symlink() for p in path.rglob("*")), "Bundle symlink")
        files={p.relative_to(root).as_posix():p.read_bytes() for p in root.rglob("*") if p.is_file()}
    else:
        with zipfile.ZipFile(path) as archive:
            dirs={"OrbitDisk.app/"+x for x in ["", "Contents/","Contents/MacOS/","Contents/Resources/",
                              "Contents/Resources/Fonts/","Contents/_CodeSignature/"]}
            require(len(archive.infolist())==len(dirs)+10 and
                    sum(e.file_size for e in archive.infolist())<=16*1024*1024, "Unexpected archive size")
            require({e.filename for e in archive.infolist() if e.is_dir()}==dirs,"Folder inventory")
            require(archive.testzip() is None, "ZIP CRC failure")
            names=archive.namelist()
            require(len(names)==len(set(names)), "Duplicate ZIP entries")
            files={}
            for item in archive.infolist():
                name=item.filename
                require(name.startswith("OrbitDisk.app/") and ".." not in name.split("/") and "\\" not in name,
                        "Unsafe ZIP path")
                mode=item.external_attr>>16
                require(item.create_system==3 and not stat.S_ISLNK(mode),"Unix modes required")
                if item.is_dir():
                    require(stat.S_ISDIR(mode) and mode & 0o777==0o755 and item.file_size==0,"Folder permissions")
                    continue
                require(stat.S_ISREG(mode) and name.startswith("OrbitDisk.app/Contents/"),"Unexpected ZIP entry")
                relative=name[len("OrbitDisk.app/Contents/"):]
                require((mode&0o777)==(0o755 if relative=="MacOS/OrbitDisk" else 0o644),"Wrong permissions")
                files[relative]=archive.read(item)
    verify_bundle(files)

if __name__=="__main__":
    for arg in sys.argv[1:]:
        verify(pathlib.Path(arg))
