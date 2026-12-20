#!/bin/bash
# Builds disk.img, the small FAT drive the DeskHop shows in config mode, with config.htm on it.
# Needs dosfstools and mtools (no root). Only the first 64 KB of the volume are kept, so the
# file must fit there: webconfig/render.py checks the size.
set -euo pipefail
cd "$(dirname "$0")"

rm -f fat.img
dd if=/dev/zero of=fat.img bs=2M count=1 status=none
mkfs.fat -F12 -n DESKHOP -i 0 fat.img >/dev/null
MTOOLS_SKIP_CHECK=1 mcopy -i fat.img ../webconfig/config.htm ::config.htm

dd if=fat.img of=disk.img bs=512 count=128 status=none
rm fat.img
