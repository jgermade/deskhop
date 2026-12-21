#!/usr/bin/python3

# Replaces config.htm inside the existing disk.img. Same result as create.sh, but it doesn't
# have to mount anything, so it works without root and on any OS.

import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
IMAGE = HERE / "disk.img"
CONFIG = HERE.parent / "webconfig" / "config.htm"
FILENAME = b"CONFIG  HTM"
LABEL = b"DESKHOPPER "

image = bytearray(IMAGE.read_bytes())
contents = CONFIG.read_bytes()

sector, cluster_sectors, reserved, fats, root_entries = struct.unpack_from("<HBHBH", image, 11)
fat_sectors, = struct.unpack_from("<H", image, 22)

fat_size = fat_sectors * sector
root = reserved * sector + fats * fat_size
data = root + root_entries * 32
cluster_size = cluster_sectors * sector

entry = next((e for e in range(root, data, 32)
              if image[e:e + 11] == FILENAME and image[e + 11] != 0x0F), None)
# The name of the drive is both in the boot sector and in the root directory
image[43:54] = LABEL
for e in range(root, data, 32):
    if image[e + 11] == 0x08:
        image[e:e + 11] = LABEL

if entry is None:
    sys.exit("disk.img has no config.htm, create it with create.sh first")

available = (len(image) - data) // cluster_size
needed = -(-len(contents) // cluster_size)
first = 2

if needed > available:
    sys.exit(f"config.htm is too big: {len(contents)} bytes, {available * cluster_size} available")

# It's the only file, so start over with an empty FAT and lay it out contiguously
fat = bytearray(fat_size)


def set_fat12(cluster, value):
    offset = cluster * 3 // 2
    pair = fat[offset] | fat[offset + 1] << 8
    pair = (pair & 0x000F) | value << 4 if cluster & 1 else (pair & 0xF000) | value
    fat[offset], fat[offset + 1] = pair & 0xFF, pair >> 8


set_fat12(0, 0xF00 | image[21])
set_fat12(1, 0xFFF)
for i in range(needed):
    set_fat12(first + i, 0xFFF if i == needed - 1 else first + i + 1)

for i in range(fats):
    start = reserved * sector + i * fat_size
    image[start:start + fat_size] = fat

struct.pack_into("<HI", image, entry + 26, first, len(contents))
image[data:] = contents.ljust(len(image) - data, b"\0")

IMAGE.write_bytes(image)
print(f"config.htm: {len(contents)} bytes, {available * cluster_size} available")
