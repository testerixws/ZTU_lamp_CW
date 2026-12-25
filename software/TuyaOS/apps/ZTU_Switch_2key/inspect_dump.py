"""Offline check of two independent Telink raw Flash reads. No device I/O."""
import argparse
import hashlib
from pathlib import Path


def inspect(data, expected=0x80000):
    print(f"size={len(data)} sha256={hashlib.sha256(data).hexdigest()}")
    errors = []
    if len(data) != expected:
        errors.append(f"expected {expected} bytes")
    if not data or data.count(data[:1]) == len(data):
        return errors + ["empty or uniform dump"]
    if errors:
        return errors
    if expected == 0x100000 and data[:0x80000] == data[0x80000:]:
        errors.append("identical halves: check actual capacity")
    mac, cfg = (0x76000, 0x77000) if expected == 0x80000 else (0xff000, 0xfe000)
    raw = data[mac:mac+8]
    print(f"MAC area @{mac:#x}: {raw.hex(' ')}")
    if raw in (bytes(8), b'\xff'*8):
        errors.append("no usable MAC in standard SDK location")
    else:
        print("IEEE candidate (previous Tuya format):", (raw[:6][::-1]+raw[6:][::-1]).hex())
        print("IEEE candidate (little endian):", raw[::-1].hex())
    sector = data[cfg:cfg+4096]
    print(f"Factory area @{cfg:#x}: non-FF={4096-sector.count(255)}")
    if sector == bytes([255])*4096:
        errors.append("erased factory sector")
    if not any(sector):
        errors.append("zero-filled factory sector")
    for offset, size in [(0,1),(0x42,2),(0x80,2),(0xc0,7),(0x100,2),(0x1c0,1)]:
        print(f"{cfg+offset:#08x}: {sector[offset:offset+size].hex(' ')}")
    headers = [hex(i) for i in range(0, expected, 4096) if data[i+8:i+12] == b'KNLT']
    print("Sector-aligned KNLT markers:", headers)
    if not headers:
        errors.append("no standard header detected, inspect layout manually")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("first", type=Path)
    parser.add_argument("second", type=Path, nargs="?")
    parser.add_argument("--reference-1m", action="store_true", help="previous 1 MiB switch only")
    parser.add_argument("--ieee", help="Expected IEEE of the board being read, for 512 KiB Telink")
    args = parser.parse_args()
    data = args.first.read_bytes()
    errors = inspect(data, 0x100000 if args.reference_1m else 0x80000)
    if args.ieee:
        from prepare_ieee import mac_field
        if args.reference_1m or len(data)!=0x80000:
            errors.append("IEEE layout comparison requires a 512 KiB read")
        elif data[0x76000:0x76008]!=mac_field(args.ieee):
            errors.append("Expected IEEE does not match SDK Telink format at 0x76000")
        else:
            print("Expected IEEE matches Telink 6+2 layout")
    if args.second:
        if args.first.samefile(args.second):
            errors.append("same file supplied twice")
        else:
            other = args.second.read_bytes()
            if other != data:
                pos = next((i for i,(a,b) in enumerate(zip(data,other)) if a != b),
                           min(len(data),len(other)))
                errors.append(f"reads differ at {pos:#x}")
            else:
                print("Reads match byte for byte")
    else:
        print("Single read only; repeatability unverified")
    for error in errors:
        print("REVIEW:", error)
    return int(bool(errors))


if __name__ == "__main__":
    raise SystemExit(main())
