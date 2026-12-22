"""Build only the upstream single-relay EM0SW2 reference on Windows. No device I/O."""
import binascii
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

BASE = Path(__file__).resolve().parent
WORK = BASE / "_build"
SDK = BASE / "tools/SDK_z.zip"
SDK_SHA256 = "81f7c49e4402b7a11cf025830506af4246de5d964656798e7916afdb4ea397f6"
REV = "2d130ef9ef685442215a929fd506dbb50a9f1ecf"


def verify(folder):
    data = (folder / "EM0SW2.bin").read_bytes()
    ota, = folder.glob("*.zigbee")
    packet = ota.read_bytes()
    if not (28 < len(data) <= 0x32000 and data[8:12] == b"KNLT"
            and int.from_bytes(data[24:28], "little") == len(data)
            and int.from_bytes(data[-4:], "little") == (binascii.crc32(data[:-4]) ^ 0xffffffff)):
        raise ValueError("Invalid Telink image or slot overflow")
    magic, version, header, flags, mfr, kind, fw = struct.unpack_from("<I5HI", packet)
    if ((magic, version, header, flags) != (0x0beef11e, 256, 56, 0)
            or struct.unpack_from("<IHI", packet, 52) != (len(packet), 0, len(data))
            or len(packet) > 0x32000 or packet[62:] != data):
        raise ValueError("Invalid OTA header or payload")
    print(f"BIN {len(data)}, slot left {0x32000-len(data)}, SHA256 {hashlib.sha256(data).hexdigest()}")
    print(f"OTA {len(packet)}, manufacturer {mfr:#06x}, type {kind:#06x}, version {fw:#010x}")
    print("EM0SW2 reference only. Do not flash TS0002.")


def main():
    WORK.mkdir(exist_ok=True)
    if not SDK.exists():
        from urllib.request import urlopen
        SDK.parent.mkdir(exist_ok=True)
        url = f"https://raw.githubusercontent.com/pvvx/TlsrSmartSwitch/{REV}/tools/SDK_z.zip"
        with urlopen(url, timeout=90) as response:
            data = response.read()
        if hashlib.sha256(data).hexdigest() != SDK_SHA256:
            raise ValueError("Unexpected SDK archive checksum")
        SDK.write_bytes(data)
    if hashlib.sha256(SDK.read_bytes()).hexdigest() != SDK_SHA256:
        raise ValueError(f"Unexpected SDK archive checksum: {SDK}")
    dest = Path(tempfile.mkdtemp(prefix="ref_", dir=WORK))
    print(dest, flush=True)
    for folder in ("src", "make_z"):
        shutil.copytree(BASE/folder, dest/folder)
    shutil.copyfile(BASE/"makefile", dest/"makefile")
    with zipfile.ZipFile(SDK) as archive:
        archive.extractall(dest/"SDK_z")
    tc = Path(os.environ.get("TC32_BIN", BASE.parent/"ZTU_Switch/_build/toolchain/tc32/bin")).resolve()
    if not (tc/"tc32-elf-gcc.exe").is_file() and shutil.which("tc32-elf-gcc"):
        tc = Path(shutil.which("tc32-elf-gcc")).parent
    if not (tc/"tc32-elf-gcc.exe").is_file():
        import tarfile
        tc = dest/"tc32/bin"
        with tarfile.open(BASE.parents[1]/"tools/tc32/tc32_win.tar.gz") as archive:
            archive.extractall(dest, filter="data")
    gitbin = Path(shutil.which("git")).parents[1]/"usr/bin"
    env = dict(os.environ, PATH=os.pathsep.join(map(str,[tc, gitbin, Path(sys.executable).parent,
                                                         os.environ["PATH"]])), TMP=str(dest), TEMP=str(dest))
    make = [shutil.which("make") or "make", "PROJECT_NAME=EM0SW2", "POJECT_DEF=-DBOARD=BOARD_EM0SW2",
            "TC32_PATH="+tc.as_posix()+"/", "CC=tc32-elf-gcc"]
    for target in [["pre-build"], ["-j4", "main-build"]]:
        subprocess.run(make+target, cwd=dest, env=env, check=True)
    verify(dest/"bin")


if __name__ == "__main__":
    main()
