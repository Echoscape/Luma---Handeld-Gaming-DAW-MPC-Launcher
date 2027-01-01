#!/bin/sh
# Builds the Luma 8 launcher for MPC OS 3.11.
#   sh build.sh            -> dist/Launchers/Luma 8/ and dist/Luma-8-Launcher-<version>.zip
#   sh build.sh --test [arm|aarch64]   only the program that test/run.py uses, with a pretend sound card (never in the zip)
# Needs: zig 0.13 (pip install ziglang==0.13.0), python3 with Pillow, fonttools and brotli.
# One static program per processor: arm64 (Live III, XL, One G2, Key 37 G2) and arm32 (the other models).
set -e
cd "$(dirname "$0")"
ZIG=${ZIG:-python3 -m ziglang}; VERSION=0.1.0; G=$PWD/build/gen; OUT="dist/Launchers/Luma 8"
mkdir -p "$G"; [ -f "$G/assets.bin" ] || python3 tools/gen_assets.py ../../web "$G"
build() { $ZIG c++ -target "$1" -mcpu="$2" -std=c++17 -O2 -ffast-math -fno-finite-math-only -static -ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter -DVERSION="\"$VERSION\"" -DASSETS="\"$G/assets.bin\"" -I"$G" src/app.cpp -o "$3" -Wl,--gc-sections -Wl,-s -pthread $4; }
if [ "$1" = --test ]; then case "$2" in
  arm) build arm-linux-musleabihf cortex_a17 build/luma-test-arm -DLUMA_TEST;; aarch64) build aarch64-linux-musl cortex_a55 build/luma-test-aarch64 -DLUMA_TEST;; *) build x86_64-linux-musl x86_64_v2 build/luma-test-x86_64 -DLUMA_TEST;; esac; exit; fi
rm -rf dist; mkdir -p "$OUT/bin" "$OUT/tiles"
build arm-linux-musleabihf cortex_a17 "$OUT/bin/luma-arm32" & build aarch64-linux-musl cortex_a55 "$OUT/bin/luma-arm64"; wait $!
python3 tools/gen_tiles.py ../../web "$OUT/tiles"
cp tile/launch.sh INSTALL.txt "$OUT/"; cp tile/idle.json tile/armed.json "$OUT/tiles/"; cp tile/idle.json "$OUT/launcher.json"; cp "$OUT/tiles/idle.png" "$OUT/button.png"; cp ../../LICENSE "$OUT/LICENSE.txt"; cp ../../web/FONT-LICENSES.txt "$OUT/"
(cd dist && python3 -c "import shutil,sys; shutil.make_archive('Luma-8-Launcher-' + sys.argv[1], 'zip', '.', 'Launchers')" "$VERSION")
ls -l dist "$OUT/bin"
