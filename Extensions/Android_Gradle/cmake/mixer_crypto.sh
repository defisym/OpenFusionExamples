#!/usr/bin/env bash
set -euo pipefail
python Extensions/SDL_Mixer/Android/build_crypto_sdk.py \
  --ndk "$ANDROID_HOME/ndk/28.2.13676358" --cache "$1/openssl" --output "$2/openssl-sdk"
