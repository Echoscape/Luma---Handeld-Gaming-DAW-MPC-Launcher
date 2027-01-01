#!/bin/bash
# Builds and signs the Luma 8 APK with the Android SDK and NDK that GitHub's runners include (no Gradle).
# usage: android/build-ci.sh <out.apk>
#   KEYSTORE_B64 / KEYSTORE_PASS / KEY_ALIAS: the release key (repository secrets). Without them the APK is signed with a
#   throwaway key: it installs, but a later build can't update it in place.
set -euo pipefail
OUT=$(realpath -m "${1:-Luma8.apk}"); HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(dirname "$HERE"); API=34; MIN=26
SDK=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-/usr/local/lib/android/sdk}}; BT=$(ls -d "$SDK"/build-tools/* | sort -V | tail -1)
NDK=${ANDROID_NDK_LATEST_HOME:-${ANDROID_NDK_HOME:-$(ls -d "$SDK"/ndk/* | sort -V | tail -1)}}; CC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
[ -f "$SDK/platforms/android-$API/android.jar" ] || { yes | "$SDK/cmdline-tools/latest/bin/sdkmanager" "platforms;android-$API" >/dev/null; }
AJ="$SDK/platforms/android-$API/android.jar"; echo "build-tools $BT, NDK $NDK"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; mkdir -p "$W/classes" "$W/dex" "$W/assets" "$W/gen"; cp "$ROOT"/web/* "$W/assets/"
for a in arm64-v8a:aarch64-linux-android armeabi-v7a:armv7a-linux-androideabi; do
  mkdir -p "$W/dex/lib/${a%%:*}"
  "$CC/${a##*:}$MIN-clang++" -std=c++17 -O3 -ffast-math -fno-finite-math-only -fPIC -shared -fvisibility=hidden -static-libstdc++ -Wall -Wno-misleading-indentation -Wno-unused-function -Wl,--gc-sections -Wl,-s -Wl,-z,max-page-size=16384 \
    -o "$W/dex/lib/${a%%:*}/libluma.so" "$HERE/jni/luma_android.cpp" "$ROOT/engine/luma_api.cpp" -laaudio -llog -lm
done
javac -nowarn -Xlint:-options -source 8 -target 8 -bootclasspath "$AJ" -classpath "$AJ" -d "$W/classes" $(find "$HERE/src" -name '*.java')
"$BT/d8" --release --min-api $MIN --lib "$AJ" --output "$W/dex" $(find "$W/classes" -name '*.class')
"$BT/aapt" package -f -0 arsc -M "$HERE/AndroidManifest.xml" -S "$HERE/res" -A "$W/assets" -I "$AJ" -F "$W/unaligned.apk"
(cd "$W/dex" && "$BT/aapt" add "$W/unaligned.apk" classes.dex lib/*/libluma.so >/dev/null)
"$BT/zipalign" -f -p 4 "$W/unaligned.apk" "$W/aligned.apk"
if [ -n "${KEYSTORE_B64:-}" ]; then
  printf '%s' "$KEYSTORE_B64" | LC_ALL=C tr -d '[:space:]"\357\273\277' | base64 -d > "$W/release.keystore" 2>/dev/null || { echo "::error::KEYSTORE_B64 isn't the base64 text of a key file"; exit 1; }
  "$BT/apksigner" sign --ks "$W/release.keystore" --ks-pass env:KEYSTORE_PASS --ks-key-alias "${KEY_ALIAS:-choplab}" --out "$OUT" "$W/aligned.apk"
else
  echo "::warning::No KEYSTORE_B64 secret: signing with a throwaway key"
  keytool -genkeypair -keystore "$W/tmp.keystore" -storepass android -keypass android -alias tmp -keyalg RSA -keysize 2048 -validity 3650 -dname "CN=Luma 8 test" >/dev/null 2>&1
  "$BT/apksigner" sign --ks "$W/tmp.keystore" --ks-pass pass:android --out "$OUT" "$W/aligned.apk"
fi
"$BT/apksigner" verify --print-certs "$OUT" | head -2; "$BT/aapt" dump badging "$OUT" | grep -E "^package|sdkVersion|native-code"; ls -l "$OUT"
