#!/bin/bash
set -euo pipefail
port=$(cd "$(dirname "$0")" && pwd)
extensions=$(cd "$port/../.." && pwd)
work=$1
output=$2
ndk="${ANDROID_HOME:?Android SDK is missing}/ndk/28.2.13676358"
export OFE_FFMPEG_PINNED_SOURCE=1
python3 "$extensions/SDL_Mixer/Android/build_crypto_sdk.py" --ndk "$ndk" --abi arm64-v8a --cache "$work/crypto" --output "$work/openssl-sdk"
python3 "$port/build_sdk.py" --ndk "$ndk" --abi arm64-v8a --cache "$work/media" --output "$work/ffmpeg-sdk" --openssl-sdk "$work/openssl-sdk"
grep -Fx 'CONFIG_HTTPS_PROTOCOL=yes' "$work/ffmpeg-sdk/arm64-v8a/config.mak"
grep -Fx 'CONFIG_OPENSSL=yes' "$work/ffmpeg-sdk/arm64-v8a/config.mak"
# Materialize FFmpeg's SONAME symlinks for the Windows consumer.
cp -RL "$work/ffmpeg-sdk" "$work/openssl-sdk" "$output/"
