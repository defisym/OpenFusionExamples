#!/bin/bash
# Supply already-built device and simulator framework directories and an empty output directory.
set -euo pipefail
device=$(cd "$1" && pwd)
simulator=$(cd "$2" && pwd)
mkdir -p "$3"
out=$(cd "$3" && pwd)
port=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$out/Fusion-iOS" "$out/FFMpegProbe"
xcodebuild -create-xcframework -framework "$device/OFEVideo.framework" -framework "$simulator/OFEVideo.framework" -output "$out/Fusion-iOS/OFEVideo.xcframework"
python3 "$port/bundle_sources.py" "$out"
for framework in "$out"/Fusion-iOS/OFEVideo.xcframework/*/OFEVideo.framework; do
    cp -R "$out/Notices" "$framework/"
done
cp -R "$port/Fusion" "$port/README.md" "$out/Fusion-iOS"
cp "$port/../../iOS/Files/FusionFiles.h" "$out/Fusion-iOS/Fusion/"
cp "$port/../../_DeLib/FileSystem.h" "$out/Fusion-iOS/Fusion/"
ditto -c -k --keepParent "$out/Fusion-iOS" "$out/FFMpeg-iOS-Fusion.zip"
if [[ ${4:-} == --fusion-only ]]; then
    exit 0
fi
cp -R "$port/Probe/"* "$out/FFMpegProbe/"
cp -R "$out/Fusion-iOS/OFEVideo.xcframework" "$out/FFMpegProbe/"
cd "$out/FFMpegProbe"
"${FFMPEG_CLI:-ffmpeg}" -v error -f lavfi -i testsrc2=size=320x180:rate=24:duration=3 \
    -f lavfi -i sine=frequency=440:sample_rate=48000:duration=3 \
    -c:v libx264 -profile:v baseline -pix_fmt yuv420p -c:a aac -shortest video.mp4
openssl enc -aes-128-cbc -K 31003200330034003500360037003800 -iv 39003000610062006300640065006600 -in video.mp4 -out video.enc
printf 'ARCHS[sdk=iphonesimulator*] = %s\n' "$(xcrun lipo -archs "$simulator/OFEVideo.framework/OFEVideo")" > Simulator.xcconfig
xcodegen generate
xcodebuild -quiet -scheme FFMpegProbe -configuration Release -destination 'generic/platform=iOS' -derivedDataPath "$out/build-device" CODE_SIGNING_ALLOWED=NO build
xcodebuild -quiet -scheme FFMpegProbe -configuration Release -destination 'generic/platform=iOS Simulator' -derivedDataPath "$out/build-simulator" build
mkdir "$out/Payload"
cp -R "$out/build-device/Build/Products/Release-iphoneos/FFMpegProbe.app" "$out/Payload/"
cd "$out"
ditto -c -k --keepParent Payload FFMpeg-iOS-arm64-unsigned.ipa
ditto -c -k --keepParent build-simulator/Build/Products/Release-iphonesimulator/FFMpegProbe.app FFMpeg-iOS-Simulator.zip
ditto -c -k --keepParent FFMpegProbe FFMpeg-iOS-Xcode.zip
