#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=dist/switch/riitarrd
if [ ! -s riitarrd.nro ] || [ "$(dd if=riitarrd.nro bs=1 skip=16 count=4 2>/dev/null)" != NRO0 ]; then
    echo "Missing or invalid riitarrd.nro. Run make package with devkitPro." >&2
    exit 1
fi
mkdir -p "$out"
cp riitarrd.nro "$out/riitarrd.nro"
cp switch/riitarrd/guitar.txt "$out/guitar.txt"
cp profiles/strum-ly.txt "$out/strum-ly.txt"
cp audio-example.txt "$out/audio-example.txt"
cp profiles/strum-dpad.txt "$out/strum-dpad.txt"
echo "Ready to copy dist/switch to the SD root."
