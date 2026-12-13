#!/usr/bin/env python3
"""Build an M5Launcher-installable merged image for Meshtastic ESP32 targets.

M5Launcher installs a merged image by reading the partition table embedded
at 0x8000: the first factory/ota_0/test app partition becomes the app slot
(sized to the measured image), and every SPIFFS/LittleFS data partition is
recreated with its label. A data partition whose payload is present in the
file is copied as-is at its declared size -- unless it is labelled
"spiffs", which the Launcher treats specially (payload copy is optional
and the partition is sized to the remaining flash). Meshtastic's factory
image does not carry the LittleFS payload, so this script appends the
littlefs image at the offset the partition table declares for it.

Usage:
    make_m5launcher_merged.py --factory firmware.factory.bin \
        --littlefs littlefs.bin -o firmware.m5launcher.bin

The result also works as a stand-alone factory image (flash at 0x0).
"""

import argparse
import hashlib
import struct
import sys

PARTITION_TABLE_OFFSET = 0x8000
PARTITION_ENTRY_SIZE = 32
APP_SUBTYPES = {0x00: "factory", 0x10: "ota_0", 0x20: "test"}
DATA_SUBTYPES = {0x81: "fat", 0x82: "spiffs", 0x83: "littlefs"}


def parse_partition_table(image: bytes):
    entries = []
    md5_stored = None
    for i in range(0, 0xC00, PARTITION_ENTRY_SIZE):
        entry = image[PARTITION_TABLE_OFFSET + i : PARTITION_TABLE_OFFSET + i + PARTITION_ENTRY_SIZE]
        if len(entry) < PARTITION_ENTRY_SIZE:
            break
        magic = entry[:2]
        if magic == b"\xeb\xeb":  # MD5 entry: 14 bytes 0xFF, then MD5 of the entries
            md5_stored = entry[16:32]
            md5_actual = hashlib.md5(image[PARTITION_TABLE_OFFSET : PARTITION_TABLE_OFFSET + i]).digest()
            if md5_stored != md5_actual:
                raise ValueError("partition table MD5 mismatch")
            break
        if magic == b"\xff\xff":
            break
        if magic != b"\xaa\x50":
            raise ValueError(f"bad partition entry magic at table offset {i:#x}: {magic.hex()}")
        ptype, subtype, offset, size = struct.unpack("<BBII", entry[2:12])
        label = entry[12:28].split(b"\0")[0].decode("ascii", "replace")
        entries.append(
            {"type": ptype, "subtype": subtype, "offset": offset, "size": size, "label": label}
        )
    if not entries:
        raise ValueError("no partition entries found (is this a factory/merged image?)")
    return entries


def measure_app_image(image: bytes, offset: int) -> int:
    """Measured ESP image size, the way M5Launcher sizes the app slot."""
    if image[offset] != 0xE9:
        raise ValueError(f"no ESP image magic at app offset {offset:#x}")
    segment_count = image[offset + 1]
    hash_appended = image[offset + 23]
    cursor = offset + 24
    for _ in range(segment_count):
        seg_size = struct.unpack("<I", image[cursor + 4 : cursor + 8])[0]
        cursor += 8 + seg_size
    end = (cursor + 15) & ~15
    end += 1  # checksum byte
    if hash_appended:
        end = (end + 15) & ~15
        end += 32  # appended SHA256
    return ((end + 15) & ~15) - offset


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--factory", required=True, help="factory bin (bootloader + partition table + app)")
    parser.add_argument("--littlefs", required=True, help="littlefs image for the data partition")
    parser.add_argument("-o", "--output", required=True, help="merged image to write")
    parser.add_argument("--flash-size", type=lambda s: int(s, 0), default=0x800000)
    args = parser.parse_args()

    factory = open(args.factory, "rb").read()
    littlefs = open(args.littlefs, "rb").read()

    entries = parse_partition_table(factory)
    apps = [e for e in entries if e["type"] == 0 and e["subtype"] in APP_SUBTYPES]
    data = [e for e in entries if e["type"] == 1 and e["subtype"] in DATA_SUBTYPES and e["subtype"] != 0x81]
    if not apps:
        raise ValueError("no factory/ota_0/test app partition in table")
    if len(data) != 1:
        raise ValueError(f"expected exactly one SPIFFS/LittleFS data partition, found {len(data)}")
    app, fs = apps[0], data[0]

    if fs["label"] == "spiffs":
        print(
            "WARNING: data partition is labelled 'spiffs'. M5Launcher may skip copying\n"
            "its payload (Ask/Avoid SPIFFS) and will size it to the remaining flash\n"
            "instead of the declared size. Use a layout with a different label\n"
            "(e.g. partitions_m5launcher.csv) for a predictable install.",
            file=sys.stderr,
        )

    if len(littlefs) != fs["size"]:
        raise ValueError(
            f"littlefs image is {len(littlefs)} bytes but partition '{fs['label']}' "
            f"declares {fs['size']} bytes; rebuild the filesystem image for this layout"
        )
    if littlefs[8:16] != b"littlefs":
        raise ValueError("littlefs image does not carry the LittleFS superblock magic")
    if len(factory) > fs["offset"] and factory[fs["offset"] : fs["offset"] + 16].strip(b"\xff"):
        raise ValueError("factory image already carries data at the filesystem offset")

    app_measured = measure_app_image(factory, app["offset"])
    if app_measured > app["size"]:
        raise ValueError(f"app image {app_measured} bytes exceeds declared slot {app['size']}")

    merged = bytearray(factory)
    if len(merged) < fs["offset"]:
        merged.extend(b"\xff" * (fs["offset"] - len(merged)))
    merged[fs["offset"] : fs["offset"] + fs["size"]] = littlefs
    # Trim trailing erased space beyond the filesystem payload.
    del merged[fs["offset"] + fs["size"] :]

    if len(merged) > args.flash_size:
        raise ValueError(f"merged image {len(merged)} bytes exceeds flash size {args.flash_size:#x}")

    # Re-verify the assembled image end to end.
    check = parse_partition_table(bytes(merged))
    assert check == entries, "partition table changed during assembly"
    assert merged[app["offset"]] == 0xE9
    assert merged[fs["offset"] + 8 : fs["offset"] + 16] == b"littlefs"

    with open(args.output, "wb") as fh:
        fh.write(merged)

    print(f"partition table (from {args.factory}):")
    for e in entries:
        if e["type"] == 0:
            kind = APP_SUBTYPES.get(e["subtype"], f"ota_{e['subtype'] - 0x10}" if 0x10 <= e["subtype"] <= 0x1F else hex(e["subtype"]))
        else:
            kind = DATA_SUBTYPES.get(e["subtype"], hex(e["subtype"]))
        print(f"  {e['label']:<10} type={e['type']} subtype={kind:<8} offset={e['offset']:#08x} size={e['size']:#08x}")
    print(f"app image measured size: {app_measured} bytes (slot declared {app['size']})")
    print(f"filesystem payload: '{fs['label']}' at {fs['offset']:#x}, {fs['size']} bytes")
    print(f"merged image: {args.output}  {len(merged)} bytes ({len(merged) / 1048576:.2f} MiB)")
    print(f"sha256: {hashlib.sha256(bytes(merged)).hexdigest()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
