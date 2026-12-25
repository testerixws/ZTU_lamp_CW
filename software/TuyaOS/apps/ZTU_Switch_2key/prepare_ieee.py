"""Offline Telink MAC field, only for the owner-supplied IEEE. No device I/O."""
import argparse
from pathlib import Path


def mac_field(ieee):
    value = bytes.fromhex(ieee.lower().removeprefix("0x").replace(":", ""))
    if len(value) != 8 or value[:3] != bytes.fromhex("a4c138"):
        raise ValueError("Expected this board family: 8-byte IEEE with Telink OUI A4:C1:38")
    # SDK_z/zigbee/mac/mac_pib.c: generateIEEEAddr, Telink 6+2 layout
    little = value[::-1]
    field = little[2:] + little[:2]
    if (field[6:] + field[:6])[::-1] != value:
        raise ValueError("Invalid IEEE round trip")
    return field


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ieee", help="Original EUI-64 of the erased board")
    args = parser.parse_args()
    field = mac_field(args.ieee)
    target = Path(__file__).resolve().parent / "backup" / "recovery" / "MAC_76000_8bytes.bin"
    target.parent.mkdir(parents=True, exist_ok=True)
    if not target.exists():
        with target.open("xb") as f:
            f.write(field)
    if target.read_bytes() != field:
        raise ValueError("Existing identity differs. No overwrite.")
    print("Offline 8-byte field only, not a sector or firmware:", target)
