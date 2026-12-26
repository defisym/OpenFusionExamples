# Fini Android JNI port

## Architecture

Android development files live in this Gradle tree: `app/src/main` for the
Java/JNI adapters, `cmake/Fini` for native/toolchain configuration and
`tests/fini` for validation and the ACE contract. Windows, Android and iOS use the same `fini::State` in
`../Fini/IniCore.h`. Only the JNI adapter dispatches JSON requests.
iOS development and Mac handoff inputs live in
`../iOS/Fini`. `../Fini` remains the Windows VS project and release staging area.

Android uses `CRunFini.java` -> `FiniNative.java` -> JNI `libfini.so` -> the shared
C++ implementation. Java handles only Fusion parameters, runtime objects, events,
file/resource resolution and lifecycle. INI storage remains SimpleIni. Windows
and mobile share `Fini/IniCore.h`; native codecs reuse `_3rdLib/Base64.h`,
`zlib.h`, `_DeLib/StrNum.h`, and the existing
`Encryption/Core.h` + `Encryption/KeyGen.h`. There is no Java encryption or INI engine.
JNI native objects have validated registry handles and explicit, idempotent cleanup.
Requests belong to Fusion's runtime thread. Java UTF-16 is converted explicitly,
including supplementary characters and embedded NUL in string codec operations.

Encryption uses the original `_DeLib/Encryption` sources. Android integration
lives in `app/src/main/cpp/Encryption` and `cmake/Encryption`; iOS integration
lives in `../iOS/Encryption`. Fini includes only CAPI.h and calls the existing
Encryption_* C ABI. Android links libfini.so against libofe_encryption.so. iOS
links the exported Objective-C++ adapter against a single dynamic OFEEncryption.framework.
Only the common runtime links libcrypto. See the shared module's README for the
packaging and framework embed/sign steps.

For iOS, CRunFini.mm uses Objective-C++ and the same C++ core; JNI is Android only.
The generated standalone `../iOS/Fini/Fini.xcodeproj` can be opened directly in Xcode.
Its FiniXCFramework scheme builds the adapter and prepares the separate shared
runtime. SDK sources are referenced locally and are never copied into plugin ZIPs.

## Windows compatibility and reviewed shared changes

The original condition IDs 0..3, action IDs 0..19 and expression IDs 0..10 are
preserved; `tests/fini/ACE.csv` records parameter order/types and generated events. Version 2/3 edit properties and keep-over-frame state are supported.
Object serialization uses Win32's 4-byte flags, 16-byte numeric CValue records,
little-endian position integers and NUL-terminated UTF-16LE strings, with the
target object's value/string counts. Invalid or mismatched object blobs are
rejected before changing the target. Runtime object fields themselves are never
reinterpreted as Windows structures. Numeric parsing uses the existing `_stof`.

Encryption reuses legacy Win32 key derivation, AES-128-CBC and PKCS#7, with raw
ciphertext and no new header. Empty passwords mean plaintext. Win64-generated
short-password assets require explicitly different derivation and are not
silently auto-detected. INI and Base64 strings are UTF-8. SimpleIni emits native
line endings (LF on mobile, CRLF on Windows); both load on either platform.

Shared changes in the PR for author review:

- One state owns the document, modification flag, auto-save target, translations
  and iteration snapshots. It calls SimpleIni directly. Windows uses wide strings,
  Android and iOS use UTF-8. Linked objects are resolved at lookup time.
- The C++ codecs handle positions and alterable values on all three platforms.
  Fusion object access and event delivery stay in each platform adapter.
- Narrowed `StrNum.h`'s include from the umbrella to its actual StringUtilities
  dependency so native builds do not require iconv for numeric parsing.
- The shared core uses the zlib API directly. Android links ZLIB::ZLIB from
  the NDK and iOS links libz from the SDK. Mobile limits decompression to 64 MiB.
  Windows builds static zlib with CMake through _3rdLib/Zlib-build/Zlib.props.
  The first build downloads the pinned source archive and verifies its SHA-256.

Intentional defensive differences: uninitialized access is safe; malformed
Base64/object data produces an empty/false result and Android `lastError` (iOS
logs the error); file loads flush and reset before reading. A failed open leaves a fresh
INI and the new auto-save target, matching Windows. Failed auto save
stops data replacement instead of discarding modified data. Release suppresses
auto save. A destroyed localization link falls back to the original text.
Android relative output names resolve under the app's files directory. Reads use
Fusion's `openHFile`, including embedded resources; writes require filesystem
paths, not content-provider URIs. iOS uses `getPathForWriting`/`loadResourceData`.

## Windows RunOnly release

Install the Fusion Windows SDK (Inc and Extensions/Lib), Visual Studio with the
v143 Win32 toolset, Python 3.10+, CMake, Git and authenticated GitHub CLI with
Actions read and dispatch access. Initialize the pinned simpleini and nlohmann
submodules. The Windows OpenSSL and zlib project targets prepare their dependencies.
For an existing SDK, set OfeOpenSSLRoot to its x86 prefix.

From the repository root in a VS developer shell:

```bat
msbuild Extensions\Fini\Fini.vcxproj /p:Platform=Win32 "/p:Configuration=Run_Only Unicode" "/p:FusionRoot=C:\Steam\steamapps\common\Clickteam Fusion 2.5"
```

The target builds the Release Unicode editor and RunOnly MFX, resolves
`fini-android` and `encryption-ios` via NativeArtifacts, then validates the staged
runtime packages and atomically replaces `Extensions/Fini_Release.zip`.
The resolver checks the local cache and matching Actions artifact before dispatching
a build of published inputs. The Android producer uses Linux, API 26, NDK r28c,
and armeabi-v7a, arm64-v8a, x86 and x86_64. Java changes only require repackaging.
The Apple producer builds the shared runtime on hosted macOS.
See [iOS export instructions](../iOS/Fini/README.md).

## Android export

Fusion selects `Data/Runtime/Android/Fini.zip` for this extension. It contains
the Java adapter, additive shrinker rules and notices. Each supported ABI has
`libfini.so`, `libofe_encryption.so` and `libc++_shared.so`. The manifest
records the bundled encryption ABI and hashes. Use the exported Gradle project
as generated. Each extension needs its own dependencies in its ZIP. Keep
shared filenames and bytes identical when packaging multiple extensions.

Frame documents live in FusionStorage under the FINI ID. Application restart
or Activity destruction releases retained native documents.

## Local development and checks

Standalone `python Extensions/_Script/Fini.py --sdk <sdk>` builds Android
with the configured NDK and locally prepared OpenSSL. Pass `--openssl <prefix>`
on Windows for prebuilt ABI prefixes, or use `--prepare-only` for tool discovery.
These development commands do not replace the release archive.

```sh
cmake -S Extensions/Android_Gradle/app/src/main/cpp/Fini -B work/fini-core -DFINI_BUILD_TESTS=ON
cmake --build work/fini-core --parallel 2
ctest --test-dir work/fini-core --output-on-failure
python3 -m unittest discover -s Extensions/Fini/tests
python3 -m unittest discover -s Extensions/Android_Gradle/tests/fini
python3 Extensions/Android_Gradle/tests/fini/run.py --json /path/to/json-20240303.jar
python3 Extensions/Android_Gradle/tests/fini/audit_native.py
```

The shared C++ tests use CMake, system OpenSSL and zlib. The separate JNI
suite adds the JDK, JSON-java and owned Fusion doubles. The core and RunOnly
workflow checks Windows staging and source ownership. The Android and iOS
workflows each resolve their own native artifact and publish their Fusion
package independently.
Run the binary audit after a local four-ABI build, or set FINI_MOBILE to the
staged Files directory and ANDROID_NDK_HOME to the NDK for a release audit.
Actual Fusion export, app build and device tests remain separate.
