#!/usr/bin/python3

# Renders the config page from templates/, minifies it and packs it compressed into a page that
# decompresses itself when opened (DecompressionStream, so no inflate code is needed). The result
# goes on the DeskHop's small FAT disk image, where it must stay well below the space left there
# (see MAX_PACKED).

import base64
import re
import sys
import zlib

import rcssmin
import rjsmin
from jinja2 import Environment, FileSystemLoader

from form import sections

TEMPLATE_PATH = "templates/"
INPUT_FILENAME = "main.html"
PACKER_FILENAME = "packer.j2"
OUTPUT_FILENAME = "config.htm"
OUTPUT_UNPACKED = "config-unpacked.htm"

# disk/disk.img is 64 KB, of which a FAT12 volume leaves 45.5 KB for files
MAX_PACKED = 44 * 1024


def render(filename, **kwargs):
    env = Environment(loader=FileSystemLoader(TEMPLATE_PATH))
    return env.get_template(filename).render(**kwargs)


def minify(html):
    """Minify inline CSS and JS, and collapse whitespace in the markup (none of it is in <pre>
    except empty ones, and the browser collapses it anyway)."""
    parts = re.split(r"(<style>.*?</style>|<script>.*?</script>|<pre[^>]*>.*?</pre>)", html, flags=re.S)
    out = []
    for part in parts:
        if part.startswith("<style>"):
            out.append("<style>" + rcssmin.cssmin(part[7:-8]) + "</style>")
        elif part.startswith("<script>"):
            out.append("<script>" + rjsmin.jsmin(part[8:-9]) + "</script>")
        elif part.startswith("<pre"):
            out.append(part)
        else:
            out.append(re.sub(r"\s+", " ", part))
    return "".join(out).strip()


def pack(payload):
    # Raw DEFLATE: drop zlib's 2-byte header and 4-byte checksum
    compressed = zlib.compress(payload.encode("utf-8"), 9)[2:-4]
    return render(PACKER_FILENAME, payload=base64.b64encode(compressed).decode("ascii"))


def write_file(payload, filename):
    with open(filename, "w", encoding="utf-8") as file:
        file.write(payload)


if __name__ == "__main__":
    webpage = render(INPUT_FILENAME, sections=sections())
    small = minify(webpage)
    packed = pack(small)

    write_file(packed, OUTPUT_FILENAME)
    write_file(webpage, OUTPUT_UNPACKED)

    print(f"{OUTPUT_UNPACKED}: {len(webpage.encode())} bytes, minified {len(small.encode())}, "
          f"{OUTPUT_FILENAME}: {len(packed.encode())} bytes (limit {MAX_PACKED})")
    if len(packed.encode()) > MAX_PACKED:
        sys.exit(f"{OUTPUT_FILENAME} is too big for the DeskHop's disk image")
