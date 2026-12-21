#!/usr/bin/python3

"""Version numbers, checks and the landing page.

  release.py version                     Print the current version, from CMakeLists.txt
  release.py bump major|minor|patch      Increase it, and print the new one
  release.py check firmware.uf2          Is it a whole firmware, with that version and the current page?
  release.py site firmware.uf2 folder    Create the site, with the firmware and the config page
"""

import binascii
import hashlib
import json
import re
import shutil
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CMAKE = ROOT / "CMakeLists.txt"
PARTS = ("MAJOR", "MINOR", "PATCH")
IMAGE_SIZE = 256 * 1024
METADATA_SIZE = 4096


def read_version():
    text = CMAKE.read_text()
    return [int(re.search(rf"^set\(VERSION_{part} (\d+)\)", text, re.M)[1]) for part in PARTS]


def as_number(version):
    """The boards compare this one, see FIRMWARE_VERSION in CMakeLists.txt"""
    return version[0] * 10000 + version[1] * 100 + version[2] + 100


def bump(part):
    version = read_version()
    index = PARTS.index(part.upper())
    version = version[:index] + [version[index] + 1] + [0] * (2 - index)

    if max(version[1:]) > 99 or as_number(version) > 0xFFFF:
        sys.exit(f"{version} doesn't fit in the 16 bits the boards use for the version")

    text = CMAKE.read_text()
    for name, value in zip(PARTS, version):
        text = re.sub(rf"^set\(VERSION_{name} \d+\)", f"set(VERSION_{name} {value})", text, flags=re.M)
    CMAKE.write_text(text)
    return version


def read_image(uf2):
    data = Path(uf2).read_bytes()
    image = b"".join(data[i + 32:i + 288] for i in range(0, len(data), 512))
    magic, number, checksum = struct.unpack_from("<IHI", image, len(image) - METADATA_SIZE)

    if len(image) != IMAGE_SIZE or magic != 0xF00D or checksum != binascii.crc32(image[:-METADATA_SIZE]):
        sys.exit(f"{uf2} is not a whole firmware")
    if number != as_number(read_version()):
        sys.exit(f"{uf2} has version {number}, expected {as_number(read_version())}")
    if (ROOT / "disk/disk.img").read_bytes() not in image:
        sys.exit(f"{uf2} has a different config page")
    if f"PAGE_VERSION = {number};" not in (ROOT / "webconfig/config-unpacked.htm").read_text():
        sys.exit("The config page is for another version, run webconfig/render.py")
    return image, number, checksum


def site(uf2, folder):
    _, number, checksum = read_image(uf2)
    version = ".".join(map(str, read_version()))
    folder = Path(folder)
    shutil.copytree(ROOT / "site", folder)

    index = folder / "index.html"
    index.write_text(index.read_text().replace("{{version}}", version))

    (folder / "config").mkdir()
    shutil.copy(ROOT / "webconfig/config-unpacked.htm", folder / "config/index.html")

    # A page can download this one, unlike the files attached to a release
    (folder / "firmware").mkdir()
    shutil.copy(uf2, folder / "firmware/deskhopper.uf2")
    (folder / "firmware/latest.json").write_text(json.dumps({
        "version": version,
        "number": number,
        "crc32": f"{checksum:08x}",
        "sha256": hashlib.sha256(Path(uf2).read_bytes()).hexdigest(),
        "file": "deskhopper.uf2",
    }, indent=2) + "\n")


if __name__ == "__main__":
    match sys.argv[1:]:
        case ["version"]:
            print(".".join(map(str, read_version())))
        case ["bump", "major" | "minor" | "patch" as part]:
            print(".".join(map(str, bump(part))))
        case ["check", uf2]:
            read_image(uf2)
            print(f"{uf2}: OK")
        case ["site", uf2, folder]:
            site(uf2, folder)
        case _:
            sys.exit(__doc__)
