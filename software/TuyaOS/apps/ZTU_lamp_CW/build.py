"""Сборка лампы штатным TC32, linker script и Router-библиотеками SDK.

Не изменяет SDK. Все промежуточные файлы, распаковка инструментов и упаковка
находятся в приложении. Debug/Release и ZTU/ZT3L используют отдельные каталоги.
QIO = bootloader + заполнение до 0x8000 + проверенное приложение; UG = OTA.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import uuid

APP = Path(__file__).resolve().parent
SDK = APP.parents[1]
BUILD = APP / "_build"
OUTPUT = APP / "output"
MODULE_IMAGE_TYPES = {"ZTU": 0xD3A3, "ZT3L": 0xD3A4}
MANUFACTURER_CODE = 0x1141
VERSION_HEADER = APP / "include/lamp_config.h"
VERSION_DEFINE = r'(?m)^#define\s+LAMP_RELEASE_VERSION\s+"([^"\r\n]+)"[ \t]*$'


def read_release_version():
    """Прочитать единственный номер текущего выпуска из lamp_config.h."""
    matches = re.findall(VERSION_DEFINE, VERSION_HEADER.read_text(encoding="utf-8"))
    if len(matches) != 1:
        raise ValueError("lamp_config.h must contain exactly one LAMP_RELEASE_VERSION")
    encode_versions(matches[0])
    return matches[0]


def next_release_version(current):
    """Повысить patch с переносом по диапазонам Tuya: 0..3, 0..3, 0..15."""
    encode_versions(current)
    major, minor, patch = map(int, current.split("."))
    patch += 1
    if patch == 16:
        patch, minor = 0, minor + 1
    if minor == 4:
        minor, major = 0, major + 1
    result = f"{major}.{minor}.{patch}"
    encode_versions(result)  # Запрет переполнения последнего выпуска 3.3.15.
    return result


def save_release_version(version_string):
    """Атомарно сохранить успешный выпуск, сохранив остальной текст заголовка."""
    encode_versions(version_string)
    original = VERSION_HEADER.read_bytes()
    text = original.decode("utf-8")
    if len(re.findall(VERSION_DEFINE, text.replace("\r\n", "\n"))) != 1:
        raise ValueError("Cannot update LAMP_RELEASE_VERSION unambiguously")
    updated = re.sub(VERSION_DEFINE, lambda m: '#define LAMP_RELEASE_VERSION "' + version_string + '"',
                     text.replace("\r\n", "\n"))
    if b"\r\n" in original:
        updated = updated.replace("\n", "\r\n")
    if updated.encode("utf-8") != original:
        staged = VERSION_HEADER.with_suffix(".h.tmp")
        try:
            staged.write_bytes(updated.encode("utf-8"))
            os.replace(staged, VERSION_HEADER)
        finally:
            staged.unlink(missing_ok=True)


def build_summary(module, debug, version_string, application_version, ota_version,
                  sdk_version, image_size, files):
    """Вернуть сводку версии и назначения всех конечных файлов для консоли/текста.

    files — пары (путь, назначение), включая сам файл сводки; размеры/хеши
    находятся в manifest, поэтому сводка не хеширует сама себя.
    """
    lines = ["Сборка успешно завершена", f"Модуль: {module}; режим: {'Debug' if debug else 'Release'}",
             f"Версия прошивки / SWBuildID: {version_string}",
             f"Basic ApplicationVersion: {application_version}; Zigbee SDK: {sdk_version}",
             f"OTA FileVersion: {ota_version} (0x{ota_version:08X})",
             f"Manufacturer: {MANUFACTURER_CODE}; Image Type: {MODULE_IMAGE_TYPES[module]}",
             f"Приложение: {image_size} / {416 * 1024} байт", "Выходные файлы:"]
    lines.extend(f"  {path.resolve()} — {purpose}" for path, purpose in files)
    return "\n".join(lines) + "\n"


def encode_versions(version_string):
    """Вернуть Tuya byte для Basic и 32-битную OTA-версию из одной SemVer.

    Верхние байты: major/minor по nibble, patch как номер Application build.
    Нижние байты — четыре nibble SDK_VERSION_ID (не версия приложения).
    Исходный диапазон Tuya 0..3.0..3.0..15 сохранён: переполнения запрещены.
    """
    if not re.fullmatch(r"(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)", version_string):
        raise ValueError("Version must be a canonical major.minor.patch")
    major, minor, patch = map(int, version_string.split("."))
    if not (0 <= major <= 3 and 0 <= minor <= 3 and 0 <= patch <= 15):
        raise ValueError("TuyaOS application version must fit 0..3.0..3.0..15")
    sdk_header = SDK / "vendor/telink_zigbee/sdk/zigbee/common/includes/zb_version.h"
    match = re.search(r"^#define\s+SDK_VERSION_ID\s+v(\d+)\.(\d+)\.(\d+)\.(\d+)\s*$",
                      sdk_header.read_text(encoding="utf-8"), re.M)
    if not match or any(int(part) > 9 for part in match.groups()):
        raise ValueError("SDK_VERSION_ID must have four decimal digits (0..9) for WindFront encoding")
    sdk_parts = tuple(map(int, match.groups()))
    sdk_code = sum(part << shift for part, shift in zip(sdk_parts, (12, 8, 4, 0)))
    application_byte = (major << 6) | (minor << 4) | patch
    ota_version = (major << 28) | (minor << 24) | (patch << 16) | sdk_code
    # Нельзя выпускать новую схему ниже установленной legacy 1.0.3 (0x43).
    if (major, minor, patch) < (1, 0, 4) or ota_version <= 67:
        raise ValueError("The new OTA scheme is supported from 1.0.4; keep older release artifacts unchanged")
    return application_byte, ota_version, ".".join(map(str, sdk_parts))


def ota_metadata(path):
    """Прочитать метаданные из реального заголовка UG и вычислить размер/хеш."""
    fields, _ = read_ota_header(path)
    data = path.read_bytes()
    fields.update(fileSize=len(data), sha512=hashlib.sha512(data).hexdigest(),
                  fileName=path.name,
                  otaHeaderString=data[20:52].split(b"\0", 1)[0].decode("ascii"))
    return fields


def write_app_config(generated, module, version_string):
    """Создать единый заголовок версий для TC32 и host-тестов, вернуть значения.

    generated — каталог назначения, module — ZTU/ZT3L, version_string — CLI.
    SDK/Flash не изменяются. Длина ZCL строки не включает байт длины и NUL.
    """
    application_version, version, sdk_version = encode_versions(version_string)
    generated.mkdir(parents=True, exist_ok=True)
    (generated / "app_config.h").write_text(
        '#ifndef ZTU_APP_CONFIG_H\n#define ZTU_APP_CONFIG_H\n'
        f'#define BUILD_FIRMNAME "{module}_lamp_CW"\n'
        f'#define FW_VERSION_HEX 0x{application_version:02x}\n'
        f'#define LAMP_OTA_FILE_VERSION 0x{version:08x}UL\n'
        f'#define LAMP_ZIGBEE_SDK_VERSION "{sdk_version}"\n'
        f'#define LAMP_FW_VERSION "{version_string}"\n'
        '#define LAMP_SW_BUILD_ID_ZCL {' + ', '.join(str(b) for b in
            bytes([len(version_string)]) + version_string.encode("ascii")) + '}\n'
        f'#define APP_MANUFACTURE_ID 0x1141\n#define APP_IMAGE_TYPE 0x{MODULE_IMAGE_TYPES[module]:04X}\n'
        f'#define MODULE_NAME "{module}"\n#define CHIP_ID "TLSR8258F1KET"\n'
        '#endif\n', encoding="utf-8")
    return application_version, version, sdk_version


def read_ota_header(path):
    """Прочитать и проверить стандартный UG, включая границы sub-elements."""
    data = path.read_bytes()
    if len(data) < 56 or struct.unpack_from("<I", data)[0] != 0x0BEEF11E:
        raise ValueError(f"Invalid Zigbee OTA header: {path}")
    header_version, header_size, control = struct.unpack_from("<HHH", data, 4)
    expected_size = 56 + (1 if control & 1 else 0) + (8 if control & 2 else 0) + (4 if control & 4 else 0)
    if header_version != 0x100 or control & ~7 or header_size != expected_size:
        raise ValueError("Unsupported or malformed Zigbee OTA header")
    if header_size > len(data) or struct.unpack_from("<I", data, 52)[0] != len(data):
        raise ValueError("Incorrect Zigbee OTA total size")
    offset, images = header_size, []
    while offset < len(data):
        if offset + 6 > len(data):
            raise ValueError("Truncated Zigbee OTA sub-element")
        tag, size = struct.unpack_from("<HI", data, offset)
        offset += 6
        if not size or offset + size > len(data):
            raise ValueError("Invalid Zigbee OTA sub-element length")
        if tag == 0:
            images.append(data[offset:offset + size])
        offset += size
    if len(images) != 1:
        raise ValueError("UG must contain exactly one upgrade image")
    manufacturer, image_type, version = struct.unpack_from("<HHI", data, 10)
    return {"manufacturerCode": manufacturer, "imageType": image_type, "fileVersion": version}, images[0]


def publish_ota_index(ug, index, version_string, image_type, version, image):
    """Подготовить временный JSON для HA: URL всегда firmware/<имя UG>."""
    fields, payload = read_ota_header(ug)
    expected = {"manufacturerCode": MANUFACTURER_CODE, "imageType": image_type, "fileVersion": version}
    if fields != expected or payload != image:
        raise ValueError("UG identity, requested version or application payload mismatch")
    staged_index = index.with_suffix(".json.tmp")
    try:
        record = {"url": "firmware/" + ug.name, **ota_metadata(ug),
                  "fileVersionString": version_string}
        staged_index.write_text(json.dumps([record], indent=2) + "\n", encoding="utf-8")
        records = json.loads(staged_index.read_text(encoding="utf-8"))
        copied_fields, copied_payload = read_ota_header(ug)
        if (records != [record] or copied_fields != expected or copied_payload != image
                or ota_metadata(ug) != {key: record[key] for key in ota_metadata(ug)}):
            raise ValueError("OTA JSON round-trip or published UG verification failed")
        os.replace(staged_index, index)
    except BaseException:
        index.unlink(missing_ok=True)
        raise
    finally:
        staged_index.unlink(missing_ok=True)


def ota_variant(index):
    """Стабильный ключ модуля/режима из имени UG/индекса, без номера выпуска."""
    return re.sub(r'_(?:OTA|UG)_\d+\.\d+\.\d+$', '', index.stem)


def publish_latest_ota(ug, index):
    """Обновить последнюю OTA-пару своего модуля/режима в output/firmware.

    В каталоге версии нет OTA JSON; там остаются UG и остальные файлы сборки.
    Общая firmware хранит UG и JSON всех модулей/режимов. Остальные варианты
    сохраняются. До проверки staging прежнее содержимое не меняется.
    """
    expected = ota_metadata(ug)
    records = json.loads(index.read_text(encoding="utf-8"))
    if len(records) != 1 or any(records[0].get(k) != v for k, v in expected.items()):
        raise ValueError("Latest OTA index does not match UG")
    if records[0]['url'] != 'firmware/' + ug.name:
        raise ValueError("OTA URL must be firmware/<UG filename>")
    root = OUTPUT.resolve()
    root.mkdir(parents=True, exist_ok=True)
    staged = root / (".ota-stage-" + uuid.uuid4().hex)
    previous = root / (".ota-previous-" + uuid.uuid4().hex)
    firmware = root / "firmware"
    # Проверить абсолютные цели до перемещения/рекурсивной очистки Windows.
    for path in (staged, previous, firmware):
        if not path.resolve().is_relative_to(root) or path.is_symlink():
            raise ValueError("OTA publication path escaped output")
    staged.mkdir()
    published = False
    try:
        # Переносим проверенные образы других вариантов. Старый выпуск только
        # текущего варианта исключается, поэтому он не накапливается в firmware.
        for old_ug in firmware.glob('*.bin'):
            if ota_variant(old_ug) == ota_variant(ug):
                continue
            if not old_ug.resolve().is_relative_to(root):
                raise ValueError('Latest OTA path escaped output')
            read_ota_header(old_ug)
            shutil.copy2(old_ug, staged / old_ug.name)
            if (staged / old_ug.name).read_bytes() != old_ug.read_bytes():
                raise ValueError('Preserved OTA copy verification failed')
            old_index = firmware / old_ug.name.replace('_UG_', '_OTA_').replace('.bin', '.json')
            if old_index.exists():
                old_records = json.loads(old_index.read_text(encoding='utf-8'))
                if (len(old_records) != 1 or old_records[0]['url'] != 'firmware/' + old_ug.name
                        or any(old_records[0].get(k) != v for k, v in ota_metadata(old_ug).items())):
                    raise ValueError('Preserved OTA JSON does not match UG')
                shutil.copy2(old_index, staged / old_index.name)
                if (staged / old_index.name).read_bytes() != old_index.read_bytes():
                    raise ValueError('Preserved OTA JSON copy verification failed')
        shutil.copy2(ug, staged / ug.name)
        if ota_metadata(staged / ug.name) != expected:
            raise ValueError("Latest OTA copy verification failed")
        target_index = staged / index.name
        target_index.write_text(json.dumps(records, indent=2) + '\n', encoding='utf-8')
        if json.loads(target_index.read_text(encoding='utf-8')) != records:
            raise ValueError('Latest OTA JSON round-trip failed')
        if firmware.exists():
            firmware.rename(previous)
        try:
            staged.rename(firmware)
            published = True
        except BaseException:
            if previous.exists():
                previous.rename(firmware)
            raise
    finally:
        for path in (staged, previous) if published else (staged,):
            if path.exists():
                shutil.rmtree(path)


def run(args, cwd=BUILD, quiet=False, **kwargs):
    """Выполнить инструмент сборки с проверкой кода завершения.

    args: список аргументов без shell; cwd: рабочая папка; quiet: писать packer.log.
    Возвращает CompletedProcess; при ошибке возбуждает CalledProcessError.
    Вызывается main; создаваемые файлы определяются конкретным инструментом.
    """
    result = subprocess.run([str(a) for a in args], cwd=cwd, check=True,
                            capture_output=True, text=True, errors="replace", **kwargs)
    if quiet:
        (cwd / "packer.log").write_text(result.stdout + result.stderr, encoding="utf-8")
    elif result.stdout.strip():
        print(result.stdout.strip())
    if not quiet and result.stderr.strip():
        print(result.stderr.strip())
    return result


def main():
    """Собрать и проверить ELF/LST/QIO/UG для параметров командной строки.

    Параметров Python/результата нет. Пишет _build и output, запускает compiler,
    linker и SDK packer; ошибки прекращают сборку. Точка входа build.ps1/CLI.
    Лимит 416 KiB соответствует drv_nv.h для используемой конфигурации 1 MiB.
    """
    parser = argparse.ArgumentParser(description=__doc__)
    versions = parser.add_mutually_exclusive_group()
    versions.add_argument("--version", help="Explicit release version; saved after successful build")
    versions.add_argument("--new-release", action="store_true", help="Increment the version in lamp_config.h")
    parser.add_argument("--module", type=str.upper, choices=MODULE_IMAGE_TYPES,
                        default="ZTU", help="Hardware module (default: ZTU)")
    parser.add_argument("--debug", action="store_true", help="Enable log output on PC4")
    args = parser.parse_args()
    try:
        current_version = read_release_version()
        args.version = (next_release_version(current_version) if args.new_release
                        else args.version if args.version is not None else current_version)
        application_version, version, sdk_version = encode_versions(args.version)
    except ValueError as error:
        parser.error(str(error))
    firmware_name = f"{args.module}_lamp_CW"
    artifact_name = firmware_name + ("_debug" if args.debug else "")
    image_type = MODULE_IMAGE_TYPES[args.module]
    version_output = OUTPUT / args.version
    version_output.mkdir(parents=True, exist_ok=True)
    # Удалить прежний индекс именно этой сборки ДО запуска любых инструментов.
    # При ошибке компиляции он не должен рекламировать предыдущий результат.
    # OTA JSON готовится вне архива, в firmware публикуется вместе с UG.
    ota_index = BUILD / 'ota_indexes' / artifact_name / f"{artifact_name}_OTA_{args.version}.json"
    ota_index.parent.mkdir(parents=True, exist_ok=True)
    (version_output / ota_index.name).unlink(missing_ok=True)
    summary_path = version_output / f"{artifact_name}_build_summary_{args.version}.txt"
    ota_index.unlink(missing_ok=True)
    summary_path.unlink(missing_ok=True)
    ota_index.with_suffix(".json.tmp").unlink(missing_ok=True)
    BUILD.mkdir(exist_ok=True)
    build = BUILD / args.module
    if args.debug:
        build = build / "debug"
    build.mkdir(parents=True, exist_ok=True)
    OUTPUT.mkdir(exist_ok=True)
    toolchain = BUILD / "toolchain"
    compiler_dir = toolchain / "tc32" / "bin"
    if not (compiler_dir / "tc32-elf-gcc.exe").exists():
        print("Extracting bundled TC32 compiler into the application...")
        toolchain.mkdir(exist_ok=True)
        with tarfile.open(SDK / "tools/tc32/tc32_win.tar.gz") as archive:
            for member in archive.getmembers():
                target = (toolchain / member.name).resolve()
                if not target.is_relative_to(toolchain.resolve()) or member.issym() or member.islnk():
                    raise ValueError(f"Unsafe toolchain archive member: {member.name}")
            archive.extractall(toolchain, filter="data")
    env = os.environ.copy()
    env["PATH"] = str(compiler_dir) + os.pathsep + env.get("PATH", "")
    env["TMP"] = env["TEMP"] = str(build)
    generated = build / "include"
    write_app_config(generated, args.module, args.version)
    roots = [APP / "include", SDK / "include", SDK / "vendor", SDK / "components", SDK / "libs"]
    includes = [generated]
    for root in roots:
        includes.extend(sorted({p.parent for p in root.rglob("*.h")}))
    defines = json.loads((SDK / "tools/templates/macro_config.json").read_text())["router"]["macro_symblos"]
    defines = [d for d in defines if not d.startswith("PA_ENABLE=")]
    defines.append(f"LAMP_TARGET_{args.module}=1")
    if args.debug:
        defines.extend(["LAMP_DEBUG=1", "ENABLE_TAL_LOG=1"])
    flags = ["-ffunction-sections", "-fdata-sections", "-Wall", "-O2", "-fshort-enums",
             "-finline-small-functions", "-std=gnu99", "-fshort-wchar", "-fms-extensions"]
    flags += ["-I" + p.as_posix() for p in includes] + ["-D" + d for d in defines]
    if args.debug:
        flags.append("-g")
    sources = sorted((APP / "src").rglob("*.c"))
    for root in [SDK / "components", SDK / "include", SDK / "vendor", SDK / "libs"]:
        sources += sorted(p for p in root.rglob("*")
                          if p.suffix in (".c", ".S") and "os" not in p.relative_to(root).parts)
    objects = []
    print(f"Building {artifact_name} {args.version} for TLSR8258 (Router)")
    try:
        for index, source in enumerate(sources):
            obj = build / f"{index:03d}_{source.stem}.o"
            print(f"[{index + 1}/{len(sources)}] {source.relative_to(SDK)}")
            run([compiler_dir / "tc32-elf-gcc.exe", *flags, "-c", "-o", obj, source], cwd=build, env=env)
            objects.append(obj)
        elf = version_output / f"{artifact_name}_{args.version}.elf"
        libraries = ["zb_router", "drivers_8258", "soft-fp",
                     "_router_tkl_telink_zigbee_release", "_router_tal_telink_zigbee_release"]
        run([compiler_dir / "tc32-elf-ld.exe", "--gc-sections", "--wrap=tkl_ota_init",
             "-L" + (SDK / "libs/tuya_lib/router").as_posix(),
             "-L" + (SDK / "libs/vendor_lib").as_posix(),
             "-T", SDK / "libs/vendor_lib/boot.link", "-Map=" + str(build / "firmware.map"),
             "-o", elf, *objects, "--start-group", *("-l" + lib for lib in libraries),
             "--end-group"], cwd=build, env=env)
        run([compiler_dir / "tc32-elf-size.exe", "-t", elf], cwd=build, env=env)
        listing = subprocess.run([str(compiler_dir / "tc32-elf-objdump.exe"),
                                  "-x", "-D", "-l", "-S", str(elf)],
                                 cwd=build, env=env, check=True, capture_output=True)
        (version_output / f"{artifact_name}_{args.version}.lst").write_bytes(listing.stdout)
        pack = build / "pack"
        pack.mkdir(exist_ok=True)
        binary = pack / f"{firmware_name}.bin"
        run([compiler_dir / "tc32-elf-objcopy.exe", "-O", "binary", elf, binary], cwd=build, env=env)
        run([SDK / "tools/OTA/tl_check_fw2.exe", binary], cwd=pack, env=env)
        image = binary.read_bytes()
        print(f"Application size: {len(image)} / {416 * 1024} bytes; free: {416 * 1024 - len(image)}")
        if len(image) > 416 * 1024:
            raise ValueError("Firmware exceeds TLSR8258 416 KiB application limit")
        boot = (SDK / "tools/OTA/telink_8258_bootloader.bin").read_bytes()
        if len(boot) > 32768:
            raise ValueError("Bootloader exceeds QIO 32 KiB reserved area")
        qio = version_output / f"{artifact_name}_QIO_{args.version}.bin"
        qio.write_bytes(boot + b"\xff" * (32768 - len(boot)) + image)
        # The SDK's OTA packer is run in a private staging directory.
        shutil.copy2(SDK / "tools/OTA/tl_ota_tool_1.0.exe", pack)
        shutil.copy2(binary, pack / "zbGitVersionCode.bin")
        (pack / "ota.ota").unlink(missing_ok=True)
        run([pack / "tl_ota_tool_1.0.exe"], cwd=pack, env=env, quiet=True,
            input=f"0x1141\n0x{image_type:04X}\n{version:08x}\n")
        packed = pack / "ota.ota"
        # Штатный packer не принимает текст заголовка. Меняется только поле
        # описания в стандартном 56-байтном заголовке, payload/QIO не меняются.
        ota_data = bytearray(packed.read_bytes())
        header_string = f"{args.module} CCT {args.version}".encode("ascii")
        if len(ota_data) < 56 or len(header_string) > 32:
            raise ValueError("Invalid OTA header or description longer than 32 bytes")
        ota_data[20:52] = header_string.ljust(32, b"\0")
        packed.write_bytes(ota_data)
        fields, payload = read_ota_header(packed)
        if fields != {"manufacturerCode": MANUFACTURER_CODE, "imageType": image_type, "fileVersion": version} or payload != image:
            raise ValueError("Incorrect Zigbee OTA module identity, version or payload")
        ug = version_output / f"{artifact_name}_UG_{args.version}.bin"
        ug.write_bytes(packed.read_bytes())
        publish_ota_index(ug, ota_index, args.version, image_type, version, image)
        # Размеры, SHA-256/SHA-512 всех конечных файлов также доступны отдельно.
        artifacts = [elf, version_output / f"{artifact_name}_{args.version}.lst", qio, ug]
        manifest = {"version": args.version, "applicationVersion": application_version,
                    "otaFileVersion": version, "zigbeeSdkVersion": sdk_version,
                    "files": [{"file": p.relative_to(version_output).as_posix(), "fileSize": p.stat().st_size,
                               "sha256": hashlib.sha256(p.read_bytes()).hexdigest(),
                               "sha512": hashlib.sha512(p.read_bytes()).hexdigest()} for p in artifacts]}
        manifest_path = version_output / f"{artifact_name}_manifest_{args.version}.json"
        manifest_path.write_text(
            json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        purposes = ["ELF: исполняемый образ и символы для отладки",
                    "LST: дизассемблирование и карта символов",
                    "QIO: первоначальная проводная прошивка с загрузчиком; не для OTA",
                    "UG: образ для Zigbee OTA-обновления"]
        summary = build_summary(args.module, args.debug, args.version, application_version,
            version, sdk_version, len(image), list(zip(artifacts, purposes)) + [
                (manifest_path, "Manifest: размеры и SHA-256/SHA-512 выходных файлов"),
                (summary_path, "Сводка сборки: версия и назначение файлов"),
                (OUTPUT / "firmware" / ug.name, "Последний OTA UG своего модуля/режима"),
                (OUTPUT / "firmware" / ota_index.name, "OTA JSON для HA; url: firmware/<имя UG>")])
        summary_path.write_text(summary, encoding="utf-8")
        publish_latest_ota(ug, ota_index)
        save_release_version(args.version)
        print(summary)
    except subprocess.CalledProcessError as error:
        ota_index.unlink(missing_ok=True)
        summary_path.unlink(missing_ok=True)
        print(error.stdout or "")
        print(error.stderr or "")
        raise
    except BaseException:
        ota_index.unlink(missing_ok=True)
        summary_path.unlink(missing_ok=True)
        raise
    finally:
        ota_index.unlink(missing_ok=True)


if __name__ == "__main__":
    # Единая кодировка русского отчёта, включая перенаправление вывода в файл.
    sys.stdout.reconfigure(encoding="utf-8")
    main()
