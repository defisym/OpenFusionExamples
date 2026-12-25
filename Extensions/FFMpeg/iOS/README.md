# FFMpeg for Fusion iOS

The iOS 17+ runtime links the same C++ player, two-slot decode worker, FFmpeg release and encryption core as the Windows and Android extensions. VideoToolbox decoding uses FFmpeg's hardware-frame transfer to produce RGBA for Fusion's CImage renderer. Frame upload and presentation run on the Fusion thread. A background worker fills two PCM blocks sized from the audio session I/O duration. AVAudioSourceNode converts staged samples to planar float stereo, and video follows the submitted audio clock. A failed VideoToolbox opening is retried with software decoding. Opening waits for the first decoded frame even when autoplay is off.

Direct HTTPS MP4 input shares Android's `FFMpegMobileInput.h` policy. It sets
`interleaved_read=0` to avoid repeated Range requests between distant tracks.
Local files, cached media and decrypted inputs retain FFmpeg defaults.

## Try the viewer

The simulator archive contains an app for the listed simulator architecture. Install it on a booted compatible simulator with `xcrun simctl install booted FFMpegProbe.app` and launch `org.openfusionexamples.FFMpegProbe`. For an iPhone, open the supplied FFMpegProbe.xcodeproj in Xcode, choose your development team and an available bundle identifier, select the phone and run. The device IPA needs a matching Apple signature and provisioning profile. The viewer can open the bundled H.264/AAC sample or a video from Files. The status reports the selected decoder path.

## Fusion export

On the Fusion editor PC, copy the included empty `Fusion/FFMpeg.ext` to `Data\\Runtime\\iPhone\\FFMpeg.ext` under your Fusion installation before exporting. This is the availability marker documented by the Clickteam iOS SDK. Keep the existing Windows FFMpeg editor extension installed. Export the iOS Xcode project, then on a Mac with the Ruby `xcodeproj` gem installed run:

```sh
ruby Fusion/install.rb /path/to/Export.xcodeproj OFEVideo.xcframework
```

The installer copies the shared FusionFiles.h from Extensions/iOS/Files.
When distributing only the Fusion folder, include that header alongside install.rb.
Local sandbox files take precedence over packaged resources. Uncached encrypted
video uses independent decryption cursors for playback and previews. For embedded
or remote encrypted inputs the application may still buffer the ciphertext.

If the export has more than one application target, append its name. The installer registers CRunFFMpeg with the exporter's loader and embeds the framework in the application target. It can be rerun after an export. It sets a minimum deployment target of iOS 17. Conditions, actions and expressions follow the desktop IDs. The two Windows cSurface pointer expressions return zero. Copy-to-texture requests select VideoToolbox; this implementation transfers decoded images to the Fusion texture through RGBA. Resources embedded by Fusion use the application loader, and cached/decrypted data follows the lifetime of that application. Network access is subject to the protocols compiled into the SDK.

## Rebuild

Use Xcode, Python 3.12+, CMake and the matching iOS SDKs. For each slice run:

```sh
python3 build_sdk.py iphoneos arm64 out/device/media --work out/device/media-build
python3 build_crypto.py iphoneos arm64 out/device/crypto --work out/device/crypto-build
python3 build_framework.py iphoneos arm64 out/device/media out/device/crypto out/device
```

Repeat for `iphonesimulator` with the simulator's architecture and a separate output directory. To package just the framework, run:

```sh
xcodebuild -create-xcframework -framework out/device/OFEVideo.framework -framework out/simulator/OFEVideo.framework -output OFEVideo.xcframework
```

FFmpeg follows the [shared major version](../ReadMe.md#selecting-the-ffmpeg-version). Each framework records the selected source version and SHA-256 for packaging. SDL2 and OpenSSL use the project's shared pins. Frameworks can be replaced and the app relinked using the source and these recipes. To create the viewer project, sample inputs, Fusion integration ZIP, simulator app and unsigned device IPA together, install XcodeGen and a host ffmpeg CLI with libx264, then run `bash package_probe.sh out/device out/simulator out/package` with a fresh packaging directory.
