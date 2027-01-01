#!/bin/sh
# Builds the Luma 8 MPC plugin folder with zig (https://ziglang.org, or: pip install ziglang).
# Output: build/ECHOSCAPE - VST - Luma 8/  -> copy it into "VST2 Plugins" on your MPC's drive.
set -e
cd "$(dirname "$0")"
ZIG=${ZIG:-python3 -m ziglang}; VERSION=1.0.0
OUT="build/ECHOSCAPE - VST - Luma 8"
FL="-std=c++17 -O2 -fPIC -shared -fvisibility=hidden -fvisibility-inlines-hidden -ffunction-sections -fdata-sections -Iframework"
ARM="-Wl,--gc-sections -Wl,-s -Wl,--version-script=exports.map"
mkdir -p "$OUT/VST/windows-intel64" "$OUT/Plugin Skins/browser_images" "$OUT"
# 64-bit file numbers: without them a 32-bit build skips samples on a drive whose file numbers are large
$ZIG c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 -D_FILE_OFFSET_BITS=64 $FL $ARM -o "$OUT/VST/luma8-arm32.so" src/Luma8.cpp & P="$!"
$ZIG c++ -target aarch64-linux-gnu.2.31   -mcpu=cortex_a55 $FL $ARM -o "$OUT/VST/luma8-arm64.so" src/Luma8.cpp & P="$P $!"
# MPC desktop software (Windows, macOS)
$ZIG c++ -target x86_64-windows-gnu $FL -o "$OUT/VST/windows-intel64/luma8.dll" src/Luma8.cpp & P="$P $!"
for k in arm64:aarch64-macos intel64:x86_64-macos; do
  key=${k%%:*}; tgt=${k#*:}; B="$OUT/VST/macOS-$key/Luma8.vst/Contents"; mkdir -p "$B/MacOS"
  $ZIG c++ -target $tgt $FL -o "$B/MacOS/luma8" src/Luma8.cpp & P="$P $!"
  cp Info.plist "$B/Info.plist"; printf 'BNDLEcLu' > "$B/PkgInfo"
done
for p in $P; do wait $p; done
rm -f "$OUT"/VST/windows-intel64/*.lib "$OUT"/VST/windows-intel64/*.pdb
cp plugin.json version.xml "$OUT/"; cp browser_images/*.png "$OUT/Plugin Skins/browser_images/"
# The touch screen. skins/ is made by skin/: node skin/art/render.js, then skin/build_skin.py <params.json: host_sim dump>
cp skins/* "$OUT/Plugin Skins/"
cp INSTALL.txt ../../LICENSE "$OUT/"; cp framework/LICENSE-MPC-SDK.txt "$OUT/"
(cd build && python3 -c "import shutil,sys; shutil.make_archive(sys.argv[1], 'zip', '.', 'ECHOSCAPE - VST - Luma 8')" "ECHOSCAPE-Luma-8-$VERSION")
ls -l build "$OUT/VST"
