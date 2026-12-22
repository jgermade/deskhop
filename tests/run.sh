#!/bin/bash
# Runs all tests at the same time: tests/run.sh [name...]
# They need a C compiler, Python 3, Node 22 or later and Chrome (see tests/page/run.mjs).

cd "$(dirname "$0")/.." || exit 1
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CC=${CC:-cc}
FLAGS="-O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=undefined"

remap() { $CC $FLAGS -Itests/remap -Isrc/include tests/remap/remap.c src/keymap.c src/remap.c src/inertia.c -o "$OUT/remap" && "$OUT/remap"; }
swap()  { $CC $FLAGS -Itests/remap -Isrc/include tests/remap/swap.c src/keymap.c src/remap.c src/inertia.c -o "$OUT/swap" && "$OUT/swap"; }
inertia() { $CC $FLAGS -Itests/remap -Isrc/include tests/remap/inertia.c src/keymap.c src/remap.c src/inertia.c -o "$OUT/inertia" && "$OUT/inertia"; }

presence() { $CC $FLAGS -Itests/presence -Isrc/include tests/presence/presence.c src/presence.c -o "$OUT/presence" && "$OUT/presence"; }

layout() { $CC $FLAGS -Itests/layout -Isrc/include tests/layout/layout.c src/mouse.c src/layout.c -lm -o "$OUT/layout" && "$OUT/layout"; }

profiles() { $CC $FLAGS -Itests/profiles -Isrc/include tests/profiles/profiles.c src/profiles.c src/layout.c -o "$OUT/profiles" && "$OUT/profiles"; }

access() {
    mkdir "$OUT/access.inc" && python3 tests/access/extract.py "$OUT/access.inc" \
        && $CC $FLAGS -Itests/access -I"$OUT/access.inc" -Isrc/include tests/access/access.c src/access.c -o "$OUT/access" && "$OUT/access"
}

update() { $CC $FLAGS -Itests/update -Isrc/include tests/update/update.c src/update.c -o "$OUT/update" && "$OUT/update"; }

copy() {
    mkdir "$OUT/include" && python3 tests/firmware-copy/extract.py > "$OUT/include/fw.inc" \
        && $CC -O2 -w -I"$OUT/include" tests/firmware-copy/copy.c -o "$OUT/copy" && "$OUT/copy"
}

# The boards also have to accept what the page sent to them
page() {
    node tests/page/run.mjs "$OUT" || return 1
    $CC -w -Itests/layout -Isrc/include tests/page/check_layout.c src/layout.c -lm -o "$OUT/check_layout" \
        && "$OUT/check_layout" "$OUT/layout.bin" \
        && $CC -w -Itests/remap -Isrc/include tests/page/check_keymap.c src/keymap.c -o "$OUT/check_keymap" \
        && "$OUT/check_keymap" "$OUT/keymap.bin"
}

TESTS=("${@:-remap swap inertia presence layout profiles access update copy page}")
read -ra TESTS <<< "${TESTS[*]}"

pids=()
for t in "${TESTS[@]}"; do
    "$t" > "$OUT/$t.log" 2>&1 &
    pids+=($!)
done

failed=0
for i in "${!TESTS[@]}"; do
    wait "${pids[$i]}" && result=ok || { result=FAILED; failed=1; }
    echo "=== ${TESTS[$i]}: $result"
    cat "$OUT/${TESTS[$i]}.log"
done
exit $failed
