"""Build TS2 or the upstream EM0SW2 reference on Windows. No device I/O."""
import binascii
import hashlib
import json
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


def verify(folder, name="EM0SW2", probe=False):
    data = (folder / (name + ".bin")).read_bytes()
    if not (28 < len(data) <= 0x32000 and data[8:12] == b"KNLT"
            and int.from_bytes(data[24:28], "little") == len(data)
            and int.from_bytes(data[-4:], "little") == (binascii.crc32(data[:-4]) ^ 0xffffffff)):
        raise ValueError("Invalid Telink image or slot overflow")
    if name == "TS2_BENCH":
        if list(folder.glob("*.zigbee")):
            raise ValueError("Unexpected OTA in bench build")
        banner = b"TS2 0.2.0 GPIO PROBE" if probe else b"TS2 0.2.0 RELAYS DISABLED"
        if not all(s in data for s in (banner, b"CHANNEL TEST",
                                       b"SDK MAC 76000=", b"SDK CFG 77000=", b"HIGH_SEEN=")):
            raise ValueError("Unexpected bench firmware version or test mode")
        print("BENCH", len(data), hashlib.sha256(data).hexdigest())
        return
    ota, = folder.glob("*.zigbee")
    packet = ota.read_bytes()
    magic, version, header, flags, mfr, kind, fw = struct.unpack_from("<I5HI", packet)
    if ((magic, version, header, flags) != (0x0beef11e, 256, 56, 0)
            or struct.unpack_from("<IHI", packet, 52) != (len(packet), 0, len(data))
            or len(packet) > 0x32000 or packet[62:] != data):
        raise ValueError("Invalid OTA header or payload")
    print(f"BIN {len(data)}, slot left {0x32000-len(data)}, SHA256 {hashlib.sha256(data).hexdigest()}")
    print(f"OTA {len(packet)}, manufacturer {mfr:#06x}, type {kind:#06x}, version {fw:#010x}")
    if name == "TS0002" and (mfr, kind, fw) != (0xea60, 0xd3a6, 0x02003001):
        raise ValueError("Unexpected TS2 OTA identity")
    print(name, "development only. Do not flash TS0002.")


def export_network(folder):
    ota, = folder.glob("*.zigbee")
    packet = ota.read_bytes()
    mfr, kind, fw = struct.unpack_from("<HHI", packet, 10)
    version = "0.2.0"
    entry = dict(url="firmware/"+ota.name, manufacturerCode=mfr, imageType=kind,
                 fileVersion=fw, fileVersionString=version, fileSize=len(packet),
                 fileName=ota.name, sha512=hashlib.sha512(packet).hexdigest(),
                 otaHeaderString=packet[20:52].rstrip(b"\0").decode("ascii"))
    stage = BASE / "output" / "firmware"
    stage.mkdir(parents=True, exist_ok=True)
    index = "ZTU_Switch_2key_OTA_"+version+".json"
    with tempfile.TemporaryDirectory(dir=stage) as tmp:
        tmp = Path(tmp)
        (tmp/ota.name).write_bytes(packet)
        (tmp/index).write_text(json.dumps([entry], indent=2)+"\n", encoding="utf-8")
        if hashlib.sha512((tmp/ota.name).read_bytes()).hexdigest()!=entry["sha512"]:
            raise IOError("Staged OTA checksum mismatch")
        for filename in (ota.name,index):
            (tmp/filename).replace(stage/filename)
    print("Local OTA candidate only:",stage/index)
    export_bin(folder,"TS0002.bin")


def export_bin(folder, filename):
    out = BASE / "out"
    out.mkdir(exist_ok=True)
    src = folder / filename
    target = out / src.name
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        staged = Path(tmp) / src.name
        shutil.copyfile(src, staged)
        if staged.read_bytes() != src.read_bytes():
            raise IOError(f"Copy mismatch: {src}")
        staged.replace(target)
    print("Exported", target)
    other = "TS2_BENCH.bin" if filename=="TS0002.bin" else "TS0002.bin"
    (out/other).unlink(missing_ok=True)


def main(two_key=False, bench=False, probe=False):
    if probe and not (two_key and bench):
        raise ValueError("GPIO probe requires isolated TS2 bench")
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
    dest = Path(tempfile.mkdtemp(prefix="bench_" if bench else "ts2_" if two_key else "ref_", dir=WORK))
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
    name = "TS0002" if two_key else "EM0SW2"
    flags = "-DBOARD=BOARD_EM0SW1 -DTS2=1" if two_key else "-DBOARD=BOARD_EM0SW2"
    if bench:
        name = "TS2_BENCH"
        flags += " -DTS2_BENCH=1"
        if probe:
            flags += " -DTS2_GPIO_PROBE=1"
    make = [shutil.which("make") or "make", "PROJECT_NAME="+name, "POJECT_DEF="+flags,
            "TC32_PATH="+tc.as_posix()+"/", "CC=tc32-elf-gcc"]
    for target in [["pre-build"], ["-j4", "bin/TS2_BENCH.bin" if bench else "main-build"]]:
        subprocess.run(make+target, cwd=dest, env=env, check=True)
    verify(dest/"bin", name, probe)
    if two_key:
        symbols = subprocess.check_output([tc/"tc32-elf-nm.exe", dest/"build"/(name+".elf")],
                                          env=env, text=True)
        names = {line.split()[-1] for line in symbols.splitlines() if line.strip()}
        if bench:
            forbidden = {"tuya_zigbee_ota","ts2_register","zb_init","nv_flashWriteNew",
                         "dev_relay_init","dev_gpios_init","set_relay_status","ts2_service"}
            required = {"uart_gpio_set", "flash_read_mid", "flash_read_page"}
            if forbidden & names or not required <= names:
                raise ValueError("Unexpected bench ELF: "+str((forbidden & names) | (required - names)))
            print("Bench ELF checks passed")
            export_bin(dest/"bin","TS2_BENCH.bin")
            return
        missing = {"ts2_preflight", "ota_init", "ts2_eps", "ts2_register", "ts2_onoff", "zcl_onOff_off", "zcl_onOff_on"} - names
        legacy = {"tuya_zigbee_ota", "dev_relay_init", "dev_gpios_init", "set_relay_status", "buttonTask",
                  "switchFirstStart", "test_nv_version"} & names
        if missing or legacy:
            raise ValueError(f"Unexpected TS2 linkage: missing={missing}, legacy={legacy}")
        if not all(v in (dest/"bin/TS0002.bin").read_bytes() for v in (b"ZTU_Switch_2key", b"\x050.2.0", b"STOP FLASH ")):
            raise ValueError("Missing TS2 model identifier")
        image = (dest/"bin/TS0002.bin").read_bytes()
        if any(tag in image for tag in (b"reset simulated", b"sim_relay=", b"CHANNEL TEST")):
            raise ValueError("Unexpected bench logic in network image")
        print("TS2 model and ELF checks passed")
        export_network(dest/"bin")


if __name__ == "__main__":
    main()
