"""Build and check ZTU_Switch ELF, QIO and Zigbee OTA with the stock TuyaOS SDK."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tarfile
from tempfile import TemporaryDirectory


APP = Path(__file__).resolve().parent
SDK = Path("D:/Develop/Tuya/Projects/Lamp_CW_ZTU/software/TuyaOS")            
BUILD = APP / "_build"
APP_OFFSET = 0x8000
APP_LIMIT = 416 * 1024
OTA_MANUFACTURER = 0x1141
OTA_IMAGE_TYPE = 0xD3A5
ROUTER_LIBS = (
    "vendor_lib/libzb_router.a",
    "vendor_lib/libdrivers_8258.a",
    "vendor_lib/libsoft-fp.a",
    "tuya_lib/router/lib_router_tkl_telink_zigbee_release.a",
    "tuya_lib/router/lib_router_tal_telink_zigbee_release.a",
)


def version_values(explicit):
    header = (APP / "include/app_config.h").read_text(encoding="utf-8")
    current = re.search(r'^#define SWITCH_RELEASE_VERSION "([^"]+)"$', header, re.M)
    if current is None:
        raise ValueError("Missing SWITCH_RELEASE_VERSION")
    version = explicit or current[1]
    if not re.fullmatch(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)", version):
        raise ValueError("Expected MAJOR.MINOR.PATCH")
    major, minor, patch = (int(value) for value in version.split("."))
    if major > 3 or minor > 3 or patch > 15:
        raise ValueError("Version does not fit the lamp-style Basic ApplicationVersion")
    sdk_version_header = SDK / "vendor/telink_zigbee/sdk/zigbee/common/includes/zb_version.h"
    sdk_version = re.search(r"^#define\s+SDK_VERSION_ID\s+v(\d\.\d\.\d\.\d)\s*$",
                            sdk_version_header.read_text(encoding="utf-8"), re.M)
    if not sdk_version:
        raise ValueError("Expected a four-digit Telink Zigbee SDK version")
    ota_version = (major << 28) | (minor << 24) | (patch << 16) | int(sdk_version[1].replace(".", ""), 16)
    return version, (major << 6) | (minor << 4) | patch, ota_version


def prepare_toolchain():
    archive_path = SDK / "tools/tc32/tc32_win.tar.gz"
    archive_id = hashlib.sha256(archive_path.read_bytes()).hexdigest()[:16]
    root = BUILD / f"tc32-{archive_id}"
    compiler_dir = root / "tc32/bin"
    if not (compiler_dir / "tc32-elf-gcc.exe").is_file():
        BUILD.mkdir(exist_ok=True)
        with TemporaryDirectory(dir=BUILD) as temp:
            staging = Path(temp) / "toolchain"
            with tarfile.open(archive_path) as archive:
                archive.extractall(staging, filter="data")
            try:
                staging.rename(root)
            except FileExistsError:
                if not (compiler_dir / "tc32-elf-gcc.exe").is_file():
                    raise
    return compiler_dir


def compile_flags(work, roots, debug):
    includes = []
    for root in roots:
        includes.extend(sorted({path.parent for path in root.rglob("*.h")}))
    macros = json.loads((SDK / "tools/templates/macro_config.json").read_text(encoding="utf-8"))
    defines = [value for value in macros["router"]["macro_symblos"] if not value.startswith("PA_ENABLE=")]
    flags = ["-std=gnu99", "-O2", "-Wall", "-fshort-enums", "-fshort-wchar",
             "-fms-extensions", "-ffunction-sections", "-fdata-sections",
             "-finline-small-functions"]
    if debug:
        defines.append("SWITCH_DEBUG=1")
        flags.append("-g")
    flags.extend(f"-D{value}" for value in defines)
    flags.extend(f"-I{path.as_posix()}" for path in (work, APP / "include"))
    for path in includes:
        flags.extend(("-isystem", path.as_posix()))
    return flags


def run(executable, args, work, env, capture=False, input_data=None):
    result = subprocess.run([executable, *args], cwd=work, env=env, capture_output=capture, input=input_data)
    if result.returncode:
        if capture:
            print(result.stderr.decode(errors="replace").strip())
        raise ValueError(f"{Path(executable).name} failed with exit code {result.returncode}")
    return result.stdout


def check_elf(elf, work, tc32, env, debug):
    data = elf.read_bytes()
    if data[:6] != b"\x7fELF\x01\x01" or len(data) < 52:
        raise ValueError("Expected a 32-bit little-endian ELF")
    kind, machine, _, entry = struct.unpack_from("<HHII", data, 16)
    if (kind, machine) != (2, 0x8800):
        raise ValueError("Expected an executable TC32 ELF")

    symbols = run(tc32 / "tc32-elf-nm.exe", ["--defined-only", elf], work, env, capture=True)
    defined = {name: int(address, 16) for address, _, name in
               (line.split() for line in symbols.decode("ascii").splitlines() if len(line.split()) == 3)}
    required = {"tuya_init_first", "tuya_init_second", "tuya_init_last", "tuya_main_loop",
                "tal_zg_nwk_status_changed_callback", "relay_service", "commissioning_service",
                "tal_zcl_specific_msg_recv_callback", "tal_zcl_general_msg_recv_callback",
                "switch_control_service", "__wrap_tkl_ota_init", "tkl_ota_init"}
    if not required <= defined.keys() or defined.get("__start") != entry:
        raise ValueError("ELF is missing the SDK startup or switch entry points")
    # TC32 ld retains undefined symbols from discarded input sections in .symtab.
    # The static link rejects unresolved live references. The ELF needs no loader.
    ph_offset = struct.unpack_from("<I", data, 28)[0]
    ph_size, ph_count = struct.unpack_from("<HH", data, 42)
    segments = [struct.unpack_from("<IIIIIIII", data, ph_offset + index * ph_size)
                for index in range(ph_count)]
    if any(segment[0] in (2, 3) for segment in segments):
        raise ValueError("ELF expects dynamic linking or an interpreter")
    if not any(kind == 1 and flags & 1 and address <= entry < address + size
               for kind, _, address, _, size, _, flags, _ in segments):
        raise ValueError("ELF entry is outside executable load segments")
    relocations = run(tc32 / "tc32-elf-objdump.exe", ["-r", elf], work, env, capture=True)
    if b"RELOCATION RECORDS FOR" in relocations:
        raise ValueError("ELF contains unapplied relocations")
    if (b"ZTU_Switch %s: startup configured" in data) != debug:
        raise ValueError("ELF diagnostics do not match the selected variant")
    return entry


def pack_ota(work, artifact, version, ota_version, image, env):
    packer = Path(shutil.copy2(SDK / "tools/OTA/tl_ota_tool_1.0.exe", work))
    (work / "zbGitVersionCode.bin").write_bytes(image)
    packer_input = f"0x{OTA_MANUFACTURER:04X}\n0x{OTA_IMAGE_TYPE:04X}\n{ota_version:08x}\n".encode("ascii")
    run(packer, [], work, env, capture=True, input_data=packer_input)
    data = bytearray((work / "ota.ota").read_bytes())
    if len(data) < 62:
        raise ValueError("Truncated Zigbee OTA image")
    magic, revision, size, control, manufacturer, image_type, file_version, _, _, total = (
        struct.unpack_from("<IHHHHHIH32sI", data)
    )
    tag, image_length = struct.unpack_from("<HI", data, size) if size == 56 else (-1, 0)
    if ((magic, revision, size, control) != (0x0BEEF11E, 0x0100, 56, 0)
            or (manufacturer, image_type, file_version) != (OTA_MANUFACTURER, OTA_IMAGE_TYPE, ota_version)
            or tag != 0 or image_length != len(image) or total != len(data) or data[62:] != image):
        raise ValueError("OTA header, length or application payload does not match the build")
    description = f"{artifact} {version}"
    data[20:52] = description.encode("ascii").ljust(32, b"\0")
    ug = work / f"{artifact}_UG_{version}.bin"
    ug.write_bytes(data)
    index = work / f"{artifact}_OTA_{version}.json"
    record = {
        "url": f"firmware/{ug.name}",
        "manufacturerCode": manufacturer,
        "imageType": image_type,
        "fileVersion": file_version,
        "fileSize": len(data),
        "sha512": hashlib.sha512(data).hexdigest(),
        "fileName": ug.name,
        "otaHeaderString": description,
        "fileVersionString": version,
    }
    index.write_text(json.dumps([record], indent=2) + "\n", encoding="utf-8")
    return ug, index


def build_firmware(work, version, basic_version, ota_version, debug, tc32):
    artifact = "ZTU_Switch_debug" if debug else "ZTU_Switch"
    (work / "version_generated.h").write_text(
        f'#define SWITCH_BUILD_VERSION "{version}"\n'
        f"#define SWITCH_BASIC_VERSION 0x{basic_version:02X}\n"
        f"#define SWITCH_OTA_FILE_VERSION 0x{ota_version:08X}UL\n"
        f"#define SWITCH_OTA_MANUFACTURER 0x{OTA_MANUFACTURER:04X}\n"
        f"#define SWITCH_OTA_IMAGE_TYPE 0x{OTA_IMAGE_TYPE:04X}\n"
        "#define SWITCH_SW_BUILD_ID {" + ", ".join(str(byte) for byte in
                                                   bytes([len(version)]) + version.encode("ascii")) + "}\n",
        encoding="ascii",
    )
    roots = [SDK / folder for folder in ("include", "vendor", "components", "libs")]
    flags = compile_flags(work, roots, debug)
    env = os.environ.copy()
    env["PATH"] = str(tc32) + os.pathsep + env.get("PATH", "")
    env["TMP"] = env["TEMP"] = str(work)

    sources = sorted((APP / "src").glob("*.c"))
    for root in roots:
        sources.extend(sorted(path for path in root.rglob("*")
                              if path.suffix in (".c", ".S") and "os" not in path.relative_to(root).parts))
    objects = []
    for index, source in enumerate(sources):
        target = work / f"{index:03d}_{source.stem}.o"
        run(tc32 / "tc32-elf-gcc.exe", [*flags, "-c", source, "-o", target], work, env)
        objects.append(target)

    elf = work / f"{artifact}_{version}.elf"
    link_map = work / "firmware.map"
    run(tc32 / "tc32-elf-ld.exe", [
        "--gc-sections", "--no-undefined", "--wrap=tkl_ota_init", "-T", SDK / "libs/vendor_lib/boot.link",
        "-Map=" + str(link_map),
        "-o", elf, *objects, "--start-group", *(SDK / "libs" / item for item in ROUTER_LIBS), "--end-group",
    ], work, env)
    entry = check_elf(elf, work, tc32, env, debug)

    binary = work / f"{artifact}.bin"
    run(tc32 / "tc32-elf-objcopy.exe", ["-O", "binary", elf, binary], work, env)
    checker = Path(shutil.copy2(SDK / "tools/OTA/tl_check_fw2.exe", work))
    run(checker, [binary], work, env)
    image = binary.read_bytes()
    boot = (SDK / "tools/OTA/telink_8258_bootloader.bin").read_bytes()
    if not len(boot) <= APP_OFFSET or not 0x1C <= len(image) <= APP_LIMIT:
        raise ValueError("Bootloader or application exceeds its Flash region")
    if image[8:12] != b"KNLT" or struct.unpack_from("<I", image, 0x18)[0] != len(image):
        raise ValueError("Incorrect Telink application magic or size")
    qio = work / f"{artifact}_QIO_{version}.bin"
    qio.write_bytes(boot + b"\xff" * (APP_OFFSET - len(boot)) + image)
    packed = qio.read_bytes()
    if (packed[:len(boot)] != boot or packed[APP_OFFSET:] != image
            or packed[len(boot):APP_OFFSET].strip(b"\xff")):
        raise ValueError("QIO layout does not match the bootloader and checked application")

    ug, index = pack_ota(work, artifact, version, ota_version, image, env)
    firmware = APP / "output" / "firmware"
    firmware.mkdir(parents=True, exist_ok=True)
    out = APP / "output" / version
    out.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(ug, out / ug.name)
    for file in (elf, qio):
        file.replace(out / file.name)
    ug.replace(firmware / ug.name)
    index.replace(firmware / index.name)
    link_map.replace(work.parent / link_map.name)
    print(f"{artifact} {version}: ELF entry 0x{entry:08X}, "
          f"application {len(image)} bytes at 0x{APP_OFFSET:X}, QIO {len(packed)} bytes, "
          f"OTA File Version 0x{ota_version:08X}")
    print(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version")
    parser.add_argument("--debug", action="store_true")
    args = parser.parse_args()
    try:
        version, basic, ota = version_values(args.version)
        tc32 = prepare_toolchain()
        work = BUILD / version / "ZTU" / ("debug" if args.debug else "release")
        work.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=work) as temp:
            build_firmware(Path(temp), version, basic, ota, args.debug, tc32)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
