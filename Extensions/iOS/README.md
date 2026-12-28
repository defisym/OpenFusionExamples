# iOS extensions

Each plugin owns a build project under this folder. FindTheWay contains its
CMake/CLI entry points, Core and Runtime adapter. Shared Runtime helpers live
in Helpers; publishing/build regression tests live in tests.

See [FindTheWay/README.md](FindTheWay/README.md) for build and artifact-transfer
commands. Build on Apple Silicon using CMake and Apple command-line tools;
device arm64 and simulator arm64 are separate platform slices. Keep private
Fusion SDK/exporter projects outside this repository.

## FindTheWay export configuration tool

After each Fusion iOS export, close Xcode and run the
[Python configurator](FindTheWay/configure_export.py) before opening the project.
From the repository root:

```sh
python3 Extensions/iOS/FindTheWay/configure_export.py /path/to/FindTheWay.xcodeproj
```

The Windows publisher also includes it in FindTheWay.ext as
`configure_findtheway_export.py`. When present in the exported folder, run:

```sh
python3 configure_findtheway_export.py .
```

It fixes arm64 settings, renamed Scheme references, required static linkage and
dependencies such as Box2D, and device/simulator FTW core selection. Use
`--dry-run` to preview; repeating the command does not duplicate configuration.
Both exported FTW archives must be present. It preserves higher minimum OS
versions and device signing; it does not rebuild the core or install advertising
SDKs. Reopen Xcode, select the App scheme, clean the build folder and build/run.

This tool is specific to FindTheWay's exported native libraries. See the
[FindTheWay instructions](FindTheWay/README.md#configure-the-fusion-export-on-mac)
for options and the complete Mac/Windows publishing workflow; other plugins
should derive their configuration from their own artifacts and targets.

## Resolve native artifacts from Windows

RunOnly verifies the local FTW handoff first. If it is missing or stale,
it uses the configured Actions artifact resolver. FFmpeg uses the same resolver
to create and install the real FFMpeg.ext from the verified Apple framework.
The runtime extension is staged under FFMpeg/ToInstall/Files/Data/Runtime/iPhone.
The corresponding dependency source archive remains available as a CI artifact.
RunOnly does not copy it into the installer. Use /p:FFMpegPackageIOS=false to
disable iOS packaging.

After exporting from Fusion, run the bundled Xcode configurator from the export
root on macOS with the Ruby xcodeproj gem installed:

```sh
ruby OFEFFMpeg/install.rb YourApp.xcodeproj Frameworks/OFEVideo.xcframework
```

The configurator links and embeds the dynamic framework and sets the adapter's
Objective-C++ compile options. The framework is already present in the .ext.

NativeArtifacts.json registers each component's source inputs, producer command
and required outputs. The resolver verifies SHA-256 hashes in the local cache
before contacting GitHub. On a cache miss it downloads a matching, unexpired
Actions artifact. If none exists, it dispatches the macOS workflow and waits for
that request to finish. Install and authenticate GitHub CLI on Windows for
remote lookup and dispatch. The workflow must exist on the configured GitHub
branch, the requested commit must be present remotely, and its inputs must
match the local checkout. Dispatch requires Actions write access. The cached
artifact is usable without GitHub CLI once it passes local verification.

FFmpeg RunOnly also requests the Linux-built Android arm64-v8a SDKs when its
local FFmpeg or OpenSSL SDK is missing or fails project validation. It uses the
checked-in FFmpeg source pin for Android and builds the JNI package on Windows.
