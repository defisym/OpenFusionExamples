#!/bin/bash
set -euo pipefail
port=$(cd "$(dirname "$0")" && pwd)
sdk=$1
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
archive=$(find "$sdk" -maxdepth 1 -name 'ffmpeg-n*.tar.gz' -print -quit)
tar -xf "$archive" -C "$work"
source=$(find "$work" -maxdepth 1 -type d -name 'FFmpeg-n*' -print -quit)
mkdir "$work/build"
cd "$work/build"
"$source/configure" --disable-autodetect --disable-everything --disable-doc \
  --disable-x86asm --disable-avdevice --disable-avfilter --disable-swscale --disable-swresample \
  --disable-ffmpeg --disable-ffplay --enable-ffprobe --enable-demuxer=mov \
  --enable-decoder=mpeg4 --enable-protocol=file,http,https,tcp,tls --enable-openssl
make -j"$(nproc)" ffprobe
python3 "$port/verify_https.py" "$work/build/ffprobe"
