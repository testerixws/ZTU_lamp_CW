"""Build the TS0002 Zigbee prototype or the isolated board test."""
import argparse
from build_reference import main

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bench", action="store_true", help="Keys/LED/UART only, no Zigbee or OTA file")
    main(two_key=True, bench=parser.parse_args().bench)
