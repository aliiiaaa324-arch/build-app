#!/usr/bin/env bash
# Builds NeonLegacy.apk (arm64) from the C++ engine.
# usage: tools/build_apk.sh <android-sdk-dir> <out-dir> [keystore]
#   NL_APK=lite: the medium / weak phone build (2K textures only: smaller download, less memory)
#   the SDK needs: ndk;27.2.12479018  build-tools;34.0.0  platforms;android-34
#   without a keystore a local self-signed one is made (fine for installing the APK yourself)
set -euo pipefail
SDK=$1; OUT=$2; KS=${3:-$OUT/neonlegacy-local.keystore}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
NDK=$SDK/ndk/27.2.12479018
BT=$SDK/build-tools/34.0.0
JAR=$SDK/platforms/android-34/android.jar
mkdir -p "$OUT"
B=$ROOT/cpp/build-android
cmake -S "$ROOT/cpp" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
      -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 -DCMAKE_BUILD_TYPE=Release >/dev/null
ninja -C "$B" neonlegacy
STAGE=$OUT/stage; rm -rf "$STAGE"; mkdir -p "$STAGE/lib/arm64-v8a" "$STAGE/assets"
cp "$B/libneonlegacy.so" "$STAGE/lib/arm64-v8a/"
"$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" "$STAGE/lib/arm64-v8a/libneonlegacy.so"
# the game data: the engine's assets plus the shared web / Godot trees (phones never load the 8K variants)
cp -a "$ROOT/cpp/assets" "$STAGE/assets/assets"
cp -a "$ROOT/web/assets" "$STAGE/assets/web_assets"
cp -a "$ROOT/godot/assets" "$STAGE/assets/godot_assets"
[ -d "$ROOT/NeonLegacy/Resources" ] && cp -a "$ROOT/NeonLegacy/Resources" "$STAGE/assets/Resources"
# high (default): every texture ships (2K / 4K / 8K) and the game picks the size by the device's memory.
# lite: the 4K and 8K variants are left out, the game falls back to 2K
if [ "${NL_APK:-high}" = lite ]; then find "$STAGE/assets" -type f \( -iname '*_4k.*' -o -iname '*_8k.*' \) -delete; fi
# the launcher icon (res/mipmap-*)
"$BT/aapt2" compile --dir "$ROOT/cpp/android/res" -o "$OUT/res.zip"
"$BT/aapt2" link -o "$OUT/base.apk" --manifest "$ROOT/cpp/android/AndroidManifest.xml" -I "$JAR" -R "$OUT/res.zip" --auto-add-overlay
( cd "$STAGE" && zip -q -r -9 -n .jpg:.png:.ktx:.ogg "$OUT/base.apk" lib assets )
"$BT/zipalign" -p -f 4 "$OUT/base.apk" "$OUT/aligned.apk"
if [ ! -f "$KS" ]; then
  keytool -genkeypair -keystore "$KS" -alias neonlegacy -keyalg RSA -keysize 2048 -validity 10000 \
          -storepass neonlegacy -keypass neonlegacy -dname "CN=NEON LEGACY, O=NEON LEGACY" >/dev/null 2>&1
fi
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:neonlegacy --key-pass pass:neonlegacy --out "$OUT/NeonLegacy.apk" "$OUT/aligned.apk"
"$BT/apksigner" verify "$OUT/NeonLegacy.apk"
rm -f "$OUT/base.apk" "$OUT/aligned.apk" "$OUT/res.zip"; rm -rf "$OUT/stage"
ls -la "$OUT/NeonLegacy.apk"
