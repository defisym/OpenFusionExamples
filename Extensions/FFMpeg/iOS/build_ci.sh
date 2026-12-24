#!/bin/bash
set -euo pipefail
port=$(cd "$(dirname "$0")" && pwd)
work=$1
output=$2
for sdk in iphoneos iphonesimulator; do
    slice="$work/$sdk"
    python3 "$port/build_sdk.py" "$sdk" arm64 "$slice/media" --work "$slice/media-build" --pinned-source
    python3 "$port/build_crypto.py" "$sdk" arm64 "$slice/crypto" --work "$slice/crypto-build"
    python3 "$port/build_framework.py" "$sdk" arm64 "$slice/media" "$slice/crypto" "$slice"
done
bash "$port/package_probe.sh" "$work/iphoneos" "$work/iphonesimulator" "$work/package" --fusion-only
cp "$work/package/FFMpeg-iOS-Fusion.zip" "$work/package/FFMpeg-iOS-dependency-sources.zip" "$output/"
