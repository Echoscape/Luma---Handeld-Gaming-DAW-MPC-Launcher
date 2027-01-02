#!/bin/sh
# Builds the Luma 8 test version for Akai's MPC Sample (firmware 1.4, Developer Mode).
#   sh build.sh                      -> dist/card/ (what goes on the microSD card) and dist/Luma-8-MPC-Sample-<version>.zip
#   sh build.sh --test [aarch64]     only the program test/run.py uses, with a pretend sound card (never in the zip)
# Needs: zig 0.13 (pip install ziglang==0.13.0), python3 with Pillow, fonttools and brotli.
set -e
cd "$(dirname "$0")"
ZIG=${ZIG:-python3 -m ziglang}; VERSION=0.1.0-test; G=$PWD/build/gen; OUT=dist/card
mkdir -p "$G"; [ -f "$G/assets.bin" ] || python3 ../launcher/tools/gen_assets.py ../../web "$G" small
build() { $ZIG c++ -target "$1" -mcpu="$2" -std=c++20 -O2 -ffast-math -fno-finite-math-only -static -ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter -Wno-c99-designator -DVERSION="\"$VERSION\"" -DASSETS="\"$G/assets.bin\"" -I"$G" src/app.cpp -o "$3" -Wl,--gc-sections -Wl,-s -pthread $4; }
if [ "$1" = --test ]; then case "$2" in
  aarch64) build aarch64-linux-musl cortex_a55 build/luma-test-aarch64 -DLUMA_TEST;; *) build x86_64-linux-musl x86_64_v2 build/luma-test-x86_64 -DLUMA_TEST;; esac; exit; fi
rm -rf dist; mkdir -p "$OUT/autorun"
build aarch64-linux-musl cortex_a55 "$OUT/autorun/luma"
cp card/autorun.sh "$OUT/"; cp card/autorun/autorun.sh card/autorun/sampleboot.txt "$OUT/autorun/"; python3 tools/gen_picture.py "$G" "$OUT/autorun/sampleboot.png"
cp INSTALL.txt "$OUT/LUMA-READ-ME.txt"; cat ../../LICENSE > "$OUT/autorun/LICENSES.txt"; for f in MAGPIE-LICENSE.txt ../../web/FONT-LICENSES.txt; do printf '\n----------------------------------------\n\n' >> "$OUT/autorun/LICENSES.txt"; cat "$f" >> "$OUT/autorun/LICENSES.txt"; done
(cd dist && python3 -c "import shutil,sys; shutil.make_archive('Luma-8-MPC-Sample-' + sys.argv[1], 'zip', 'card')" "$VERSION")
ls -l dist "$OUT" "$OUT/autorun"
