"""Check two local Debug builds and package only the newer UG for Zigbee2MQTT."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import argparse
import hashlib
import json
import build


def verify(version):
    basic, number, _ = build.encode_versions(version)
    root = build.OUTPUT / version
    base = "ZTU_Switch_debug"
    manifest = json.loads((root / f"{base}_manifest_{version}.json").read_bytes())
    if (manifest["version"], manifest["applicationVersion"], manifest["otaFileVersion"]) != (version, basic, number):
        raise ValueError("Build manifest version mismatch")
    ug = root / f"{base}_UG_{version}.bin"
    qio = root / f"{base}_QIO_{version}.bin"
    for path in (ug, qio):
        meta = next(x for x in manifest["files"] if x["file"] == path.name)
        data = path.read_bytes()
        if len(data) != meta["fileSize"] or hashlib.sha256(data).hexdigest() != meta["sha256"]:
            raise ValueError(f"Corrupt artifact: {path.name}")
    fields, payload = build.read_ota_header(ug)
    if fields != dict(manufacturerCode=0x1141, imageType=0xD3A5, fileVersion=number):
        raise ValueError("Incorrect ZTU_Switch OTA identity")
    if payload != qio.read_bytes()[0x8000:] or payload[8:12] != b"KNLT":
        raise ValueError("OTA payload mismatch")
    print(f"{version}: 0x{number:08X} ({number}), {ug.stat().st_size} bytes")
    return number, ug


def package(old, new):
    installed, _ = verify(old)
    candidate, ug = verify(new)
    if candidate <= installed:
        raise ValueError("Target FileVersion must be higher")
    index = build.OUTPUT / "firmware" / ug.name.replace("_UG_", "_OTA_").replace(".bin", ".json")
    record, = json.loads(index.read_bytes())
    url = "firmware/" + ug.name
    if record != dict(build.ota_metadata(ug), url=url, fileVersionString=new):
        raise ValueError("Index or SHA-512 does not match UG")
    if (build.OUTPUT / url).read_bytes() != ug.read_bytes():
        raise ValueError("Published image differs from archive")
    dest = ug.parent / f"ZTU_Switch_debug_Z2M_{new}.zip"
    with ZipFile(dest, "w", ZIP_DEFLATED) as z:
        z.write(index, index.name)
        z.write(ug, url)
    with ZipFile(dest) as z:
        if z.testzip() or z.read(index.name) != index.read_bytes() or z.read(url) != ug.read_bytes():
            raise ValueError("ZIP verification failed")
    print(dest)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("installed")
    cli.add_argument("target")
    args = cli.parse_args()
    package(args.installed, args.target)
