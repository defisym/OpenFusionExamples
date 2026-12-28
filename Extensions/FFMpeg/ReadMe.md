# ReadMe

FFMpeg object for fusion.

for more information, please check the [Help File](https://github.com/defisym/OpenFusionExamples/blob/master/Extensions/FFMpeg/ToInstall/Files/Help/FFMpeg/FFMpeg.md)

## Building the Windows plugin

Open `FFMpeg.sln` and build a Win32 configuration. The plugin references two utility projects: `SDLDependencies` prepares the combined SDL2/MixerX SDK, and `FFmpegDependencies` downloads and prepares the prebuilt FFmpeg SDK. CMake 3.21+ is required; the Visual Studio bundled CMake is detected automatically. No FFmpeg source build or extra submodule is required.

### Selecting the FFmpeg version

Set `OFE_FFMPEG_MAJOR` in [FFmpegVersion.cmake](../_3rdLib/FFmpeg-build/FFmpegVersion.cmake) to select a release line. The default is **9.x**. SDK preparation checks the five most recent [Win32 releases](https://github.com/defisym/FFmpeg-Builds-Win32/releases) once per day. It chooses the highest matching stable version, then the newest dated build with a SHA-256 digest for the shared LGPL ZIP. The moving `latest` alias and master builds are skipped.

If GitHub cannot be reached, the resolver uses cached metadata or the bundled 9.1 build. Set the environment variable `OFE_FFMPEG_OFFLINE=1` to skip metadata refresh. An explicit `OFE_FFMPEG_ARCHIVE` uses the bundled checksum. Android and iOS use the matching upstream release tag. The bundled tag has a recorded source hash. For a new tag the first download trusts GitHub over HTTPS and stores its SHA-256 locally for subsequent builds.

The generated SDK is `Extensions/_3rdLib/FFmpeg-sdk`, preserving the package's `include`, `lib`, `bin`, license and other files. Downloads are cached under `FFmpeg-build/out`; both directories are ignored by Git. Preparation is serialized and reused when the configuration and required files match. Only Win32 packages are supported by this dependency target.

`FFMpegDependencies.h` reads `LIBAV*_VERSION_MAJOR` and `LIBSW*_VERSION_MAJOR` from the selected SDK headers and expands `OFE_FFMPEG_DEPENDENCIES` into Fusion's static `GetDependencies()` list. DLL major versions are not maintained in the plugin source. Preparation also verifies that all seven matching DLLs and MSVC import libraries exist and that the DLLs are x86. This synchronizes DLL names with the headers; upgrades can still require FFmpeg API changes in the plugin.

### Existing SDKs and manual preparation

Set the MSBuild property `OfeFFmpegRoot` in your user property sheet or on the build command line to keep using an existing shared SDK, such as `D:\Dev\FFMpeg`, containing `include` and `lib`. An external root disables automatic preparation by default. `OfeAutoBuildFFmpeg=false` disables it explicitly, and `OfeFFmpegCMake` selects another CMake executable if necessary. These settings are shared by the plugin and utility project through the usual platform user property sheet.

From the repository root, prepare the default SDK manually:

```powershell
cmake -DOFE_ARCH=x86 -P Extensions/_3rdLib/FFmpeg-build/EnsureSDK.cmake
```

You can also download the ZIP with a browser and place it, without renaming or extracting, at:

```text
Extensions/_3rdLib/FFmpeg-build/out/downloads/ffmpeg-n9.1-58-gdc3fa0e87b-win32-lgpl-shared-9.1.zip
```

The dependency target checks this file and its hash-named cache before downloading. A matching SHA-256 avoids downloading the ZIP again. A mismatched cache is reported and skipped; the original-name ZIP is left untouched and the target downloads the configured package. A `.part` file is an incomplete download and is not reused. Use the filename corresponding to the configured version and variant when updating dependencies.

For an offline build, add `-DOFE_FFMPEG_ARCHIVE="D:/Downloads/ffmpeg-n9.1-58-gdc3fa0e87b-win32-lgpl-shared-9.1.zip"`; the same pinned SHA-256 is still required. `-DOFE_FFMPEG_ROOT="D:/Dev/FFMpeg"` selects a different SDK destination for manual preparation; use the same path for `OfeFFmpegRoot` when compiling the plugin.

After rebuilding the edit-time and runtime `.mfx` files, deploy the seven FFmpeg DLLs from the SDK's `bin` directory into the Fusion root and `Data/Runtime/Unicode`, alongside the matching SDL DLLs. Dependency preparation does not copy DLLs into a Fusion installation. Check the updated `GetDependencies()` names when replacing an existing installation.

## Android JNI port

See [Android build, rendering and compatibility notes](Android/README.md). The Android
backend uses FFmpeg with MediaCodec/SurfaceTexture hardware rendering, RGBA software
uploads, shared SDL Mixer X PCM output and Fusion's native Java runtime/file interfaces. `Run_Only Unicode` builds
publish the four-ABI Android ZIP through `_Script/FFMpeg.py`, like FTW. Set
`/p:FFMpegPackageAndroid=false` to build only the Windows runtime. Android publishing
requires a separately prepared Android FFmpeg SDK (`OFE_FFMPEG_ROOT`) or the source
build tools described in the Android notes.

The [combined Android build/file guide](../Android_Gradle/Media-JNI.md) explains
building/installing both ZIPs, shared dependency versions, native application
storage, and readable paths/assets/embedded files/content URIs with Android grants.
