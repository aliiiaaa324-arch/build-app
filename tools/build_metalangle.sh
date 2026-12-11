#!/usr/bin/env bash
# Build MetalANGLE.framework (OpenGL ES 3 on Apple Metal, BSD licence, github.com/kakashidinho/metalangle) for iPhone.
# usage: tools/build_metalangle.sh <out dir>   (macOS with Xcode; ~15-25 min the first time, then cached by CI)
set -euo pipefail
OUT="$1"
REV="${METALANGLE_REV:-ec925142edeb1da3158fd8710ecc6dc2fb1f1f97}"
SRC="${RUNNER_TEMP:-/tmp}/metalangle"
ok() { [ -f "$1/MetalANGLE" ] && [ -f "$1/Headers/GLES3/gl3.h" ]; }
if ok "$OUT/MetalANGLE.framework"; then echo "MetalANGLE.framework already in $OUT"; exit 0; fi
rm -rf "$OUT"   # an incomplete framework (no binary or headers) is rebuilt
rm -rf "$SRC"
git clone --filter=blob:none https://github.com/kakashidinho/metalangle "$SRC"
git -C "$SRC" checkout -q "$REV"
bash "$SRC/ios/xcode/fetchDependencies.sh"
xcodebuild build -project "$SRC/ios/xcode/OpenGLES.xcodeproj" -scheme MetalANGLE -sdk iphoneos -configuration Release \
  -destination 'generic/platform=iOS' -derivedDataPath "$SRC/dd" \
  IPHONEOS_DEPLOYMENT_TARGET=15.0 ONLY_ACTIVE_ARCH=NO ARCHS=arm64 \
  CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="" 2>&1 | grep -E "error:|warning: unable|BUILD" || true
FW="$SRC/dd/Build/Products/Release-iphoneos/MetalANGLE.framework"   # not the link stub under Intermediates.noindex
[ -d "$FW" ] || FW=$(find "$SRC/dd/Build/Products" -path '*Release-iphoneos/MetalANGLE.framework' -type d | head -1)
test -n "$FW"
find "$FW" -maxdepth 3 | head -40
ok "$FW" || { echo "MetalANGLE.framework is incomplete (no binary or GLES3 headers)"; exit 1; }
mkdir -p "$OUT" && cp -R "$FW" "$OUT/"
cp "$SRC/LICENSE" "$OUT/MetalANGLE-LICENSE.txt"
ls -la "$OUT/MetalANGLE.framework" | head
