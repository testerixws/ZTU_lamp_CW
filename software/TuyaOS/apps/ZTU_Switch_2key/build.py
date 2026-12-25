"""Build the TS0002 Zigbee prototype or the isolated board test."""
import argparse
from build_reference import main

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--probe", action="store_true", help="Drive PC4/PC0 on isolated control PCB only")
    modes.add_argument("--bench", action="store_true", help="Keys/LED/UART only, no Zigbee or OTA file")
    args = parser.parse_args()
    main(two_key=True, bench=args.bench or args.probe, probe=args.probe)
