# Android FFMpeg and SDL Mixer

Both extensions use JNI and **one SDL Mixer X audio device**, with the same SDL2,
Mixer X, AudioCodecs and SoundTouch revisions selected for Windows. FFmpeg's
release/source hash comes from the Windows `FFmpegVersion.cmake`. Fusion object,
event, file and rendering access stays in Java. The extensions do not replace
`RuntimeAndroid.zip`, the Activity, manifest or Gradle exporter templates.

## Build and install

Python 3.12+, NDK r28c and CMake 3.22+ are required. From the repository root:

```sh
# Linux/WSL/macOS with the corresponding host NDK: build FFmpeg's Android SDK.
python3 Extensions/FFMpeg/Android/build_sdk.py \
  --ndk /path/to/android-ndk-r28c \
  --output /path/to/ffmpeg-android-sdk

# These publishers also work on Windows with its Windows NDK and prepared SDK.
python3 Extensions/_Script/SDL_Mixer.py
python3 Extensions/_Script/FFMpeg.py --ffmpeg-sdk /path/to/ffmpeg-android-sdk
```

`ANDROID_HOME`/`ANDROID_SDK_ROOT` use FTW's SDK discovery. Supply `--ndk` and
`--cmake` together to use explicit tools. On Windows use `python` or `py -3`;
`SDL_Mixer_Android.bat` and `FFMpeg.bat` in `Extensions/_Script` are the entry points.
FFmpeg source compilation needs bash/make and the Linux/macOS NDK; ordinary Windows
Python cannot run that source build. Prepare the SDK under WSL using a **Linux**
NDK, with the output on a Windows-accessible path, then set `OFE_FFMPEG_ROOT` to
its Windows path before building the Visual Studio projects. The SDL/AudioCodecs
and JNI builds themselves use the Windows NDK normally.

Both publishers default to the same audio source/build cache under
`Extensions/SDL_Mixer/Android/out`. Custom caches must agree: SDL uses `--sources`
and `--build-root`; FFmpeg uses `--audio-sources` and `--audio-build-root`.
The FFmpeg SDK defaults to `Extensions/_3rdLib/FFmpeg-sdk-Android`, separate from
Windows' `FFmpeg-sdk`. Missing/stale SDKs are rebuilt on supported hosts; version,
source SHA and ABI validation prevents silently using another Android version.

The outputs are:

- `Extensions/SDL_Mixer/ToInstall/Files/Data/Runtime/Android/SDL_Mixer.zip`
- `Extensions/FFMpeg/ToInstall/Files/Data/Runtime/Android/FFMpeg.zip`

Copy the ZIPs **unextracted** into Fusion's `Data/Runtime/Android` directory, then
export the application normally. Each ZIP is standalone. When both are installed,
use ZIPs from the **same revision/build caches**: the shared Java sources, SDL
bindings, SDL2/Mixer X/audio libraries and libc++ overlap intentionally and must
match. Rebuild/reinstall both when updating shared dependencies. Runtime ABI 2
adds PCM streaming; an older `libofe_audio.so` cannot serve the new FFmpeg binary.

`Run_Only Unicode` publishes Android ZIPs after the Windows builds. To build the
Windows runtimes alone, set `/p:SDLMixerPackageAndroid=false` and
`/p:FFMpegPackageAndroid=false`. Existing SDL_Mixer Windows archive packaging is
unchanged. First-time source/codec builds can take several minutes.

For the repository's development Gradle app, pass
`-POFE_SDL_MIXER_SOURCES=/path/to/prepared/audio/sources` and
`-POFE_FFMPEG_ROOT=/path/to/ffmpeg-android-sdk`, after preparing the audio SDK
with its publisher/builder. For a custom audio build root, also pass
`-POFE_SDL_MIXER_BUILD_ROOT=/path/to/audio-builds`. Export ZIPs already contain their
native libraries, so normal Fusion exports do not rebuild dependencies.

## Reading files

Use the same path string in either extension's existing play/open/cache action.
No new Fusion object is needed for file access. The adapters use
`CRunApp.openHFile()` for Fusion embedded files and OBB/platform resolution, plus
Android's native file, assets, URL and ContentResolver APIs. Sources needing a
seekable native filename are materialized in private cache storage and retained
until the decoder finishes using them. FFmpeg directly reads seekable
`content://` descriptors (including bounded asset ranges) through the shared
random-access AVIO reader; it does not implicitly copy a selected movie even
when the Cache property is enabled. The explicit Cache action can still
materialize a source for reuse. AES keys use Windows' UTF-16/Win32 derivation.

| Input | Example | Requirement |
| --- | --- | --- |
| Fusion embedded binary | The original embedded file name/path, including a Windows path exported by Fusion | Include the file in the Fusion application; native `openHFile` resolves it |
| APK asset | `asset://music/tone.ogg`, `file:///android_asset/music/tone.ogg` | Include the file as an Android asset |
| Asset/`mmf` fallback | `tone.wav` | Matching asset, with an `mmf/` fallback |
| Ordinary local file | `/storage/emulated/0/Android/data/<package>/files/movie.mp4` | A real path the application can read |
| File URI | `file:///.../movie%20name.mp4` | Same permissions as the corresponding local path |
| Android document/media URI | `content://...` from a file picker or MediaStore | A valid read grant, or applicable media permission |
| HTTP/HTTPS | `https://example.org/movie.mp4` | Internet permission; Android's cleartext policy applies to HTTP |

On modern Android, `/sdcard/...` is not unrestricted desktop file access. Prefer a
Storage Access Framework document URI and retain its read grant when playback must
survive application restarts. URI permission acquisition/persistence belongs to the
file picker/exported application. The media extensions consume the supplied grant;
they do not request broad storage permissions or display an unsolicited picker.
If reading media through MediaStore, configure the appropriate Android media
permissions in the application. App-private and app-specific external files need
no broad storage permission. An arbitrary Windows filesystem path cannot refer to
a device file unless Fusion resolves it as an embedded binary.

Both extensions report open failures through their existing behavior/logs. Inspect
`OFE.FFMpeg`/`OFE.SDL_Mixer` in logcat for missing files, denied URI grants, bad AES
keys or unavailable decoders. FFmpeg URI playback requires a seekable descriptor
or a previously explicitly cached source. A pipe/stream-only provider fails
instead of silently copying a potentially huge input; use a local file or
explicitly cache it first. File materialization, decoder open and seek remain
synchronous; explicit large copies/downloads and slow providers can still block
the run thread.
MIDI soundfonts/instrument configuration remain external data, as with Mixer X on
Windows; compiling the MIDI decoders does not bundle instrument banks.

## Playback and lifecycle

SDL Mixer keeps streams, channel settings, binary cache and source leases in
Fusion's native `CExtStorage` (SMIX). Destroying the last frame instance only
unbinds it. Playback and maintenance continue in frames without an instance;
Restart Frame preserves state, Restart Application clears it, and application exit
releases it. Subapps have independent state and share only the output device.

FFmpeg decoders/textures are per object, as on Windows. Its materialized-file cache
is application-owned native storage (FFMG). Closing an instance releases that
reader; cached files survive until erase, application restart or exit. Active
readers remain valid across cache erase. Shared lifecycle adaptation observes
existing runtime state (including the file cleared by `endApplication()`) and Activity callbacks because CExtStorage has no lifecycle
hooks; no fake global object or second global-state registry is introduced.

FFmpeg PCM uses independent Mixer X chunk/effect channels, following Windows SMI;
SDL Mixer uses Mixer X music streams. FFmpeg's JNI calls the original C++
`FFMpeg` class and its `FFMpegAdapter`/`CopyAdapter` factories, adding Android
MediaCodec/GLES adaptors beside the Windows implementations. Seek flushes shared
decoder/filter/resampler state. The original libavfilter atempo chain preserves
FFmpeg pitch; SoundTouch remains available to SDL Mixer. Native audio callbacks
drive the shared C++ media clock. Muted/no-audio video uses a monotonic clock. Focus loss freezes
shared audio; application suspension and user pause remain separate.

Hardware rendering uses MediaCodec -> SurfaceTexture -> an OES-to-2D copy on the
Fusion GL thread. Software rendering uses FFmpeg RGBA -> JNI -> GLES texture
upload. Fusion draws both through its native ITexture/renderer, ink effects and
shaders. Hardware initialization failure falls back to software. Android has no
Windows cSurface/native-address ABI: FFmpeg surface-pointer expressions return 0;
SDL raw-address expressions return an empty string/0. Handled-memory SDL input
uses bounded opaque names and remains supported.

See each extension's `Android/README.md` for dependency/build recipes and validation.
Full licensed Fusion exports and physical-device/route behavior still need user
validation; independent APK/fixture checks are not a full Fusion export test.

## Shared encryption and deferred Encrypter runtime

The media ports now use master's shared C++ encryption core through
`MediaCrypto` / `libofe_crypto.so`. Password expansion and AES-128-CBC/PKCS#7
buffering run in the original `Encryption/KeyGen.h` and C API, including on
Windows; there is no production Java Cipher/key-derivation implementation.
Java retains Fusion's file resolver, application storage and lease ownership.
Uncached encrypted video now uses the seekable C reader from libofe_crypto.
Seekable content descriptors use the same C reader without temporary ciphertext
or plaintext files. Explicit caching and Mixer retain the existing
materialization behavior; other stream-only resources can still require a
temporary file. JNI passes
UTF-16 units and explicitly selects legacy Win32 seed width even on arm64/x86_64.

Android OpenSSL follows `Extensions/_3rdLib/Encrypt-build/EncryptVersion.cmake`,
currently 3.6.5 with its pinned vcpkg revision. `SDL_Mixer/Android/build_crypto_sdk.py`
verifies the source SHA512 from that pinned port and prepares per-ABI static SDKs.
CMake auto-prepares missing/stale SDKs on supported Linux/WSL hosts. Supply
`OFE_ENCRYPT_ROOT` for an existing SDK; `OFE_ENCRYPT_AUTO_DEPLOY=OFF` rejects stale
version/revision/API/ABI inputs. Windows publishing can reuse an Android SDK built
under Linux/WSL with its matching NDK. The SDK's default Android path is
`Extensions/_3rdLib/Encrypt-sdk-Android`, separate from the Windows SDK.
Both exports ship identical `libofe_crypto.so`, original core sources, OpenSSL
source archive/hash/license and build recipe. OpenSSL is statically linked into
the owned JNI library; no process-wide OpenSSL shared library is introduced.

Shared core/JNI regressions pass the supplied old Windows ciphertext and JCE
reference vectors, including Unicode/NUL/surrogate units, short-key Win32 seeds,
empty/padding boundaries and errors. A 32-bit Android API 21–23 file-I/O issue is
handled inside FileSource with narrowly scoped macros; other platforms retain
their original path. Four-ABI crypto JNI cross-builds target API 21. These are
native builds and host/fixture tests, not a new device or full Fusion APK run.

```sh
python3 Extensions/Android_Gradle/tests/media_crypto/run.py --cmake /path/to/cmake
python3 Extensions/Android_Gradle/tests/sdl_mixer/compile_android.py \
  --android-jar /path/to/android.jar --crypto-library-dir /path/to/crypto-build/lib
```

The standalone Encrypter extension's Android ACE/runtime/export work remains
separate and deferred. See [its status](../Encrypter/ReadMe.md#android-status--shared-core-reviewed-extension-runtime-deferred).
