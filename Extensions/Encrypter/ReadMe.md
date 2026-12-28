# Encrypter

[Usage and mobile export steps](ToInstall/Files/Help/Encrypter/Encrypter.md)

## Runtime

Windows `Main.h`, `Main.cpp` and `Func.h` define the contract. Action 0 encrypts
and action 1 decrypts. Both take two PARAM_FILENAME2 values followed by a
PARAM_EXPSTRING key. There are no conditions, expressions, properties or
application-owned objects. The action returns after the file operation.

Android uses `CRunEncrypter.java`, the existing AndroidFiles and FusionInput
resolvers and a streaming JNI adapter. iOS uses `CRunEncrypter.mm`, FusionFiles,
security-scoped URLs and Fusion resources. Both pass the original UTF-16LE units
to `Encryption_DeriveKeyAndIv` and stream through `Encryption_EncryptReader` or
`Encryption_DecryptReader`. These call the same C++ implementation as Windows.
Local writes finish in a sibling temporary file before replacement.

## Windows release

Use the private Fusion Windows SDK under Inc and Extensions/Lib, MSVC v143,
Python 3.11+, Android SDK with NDK 28.2.13676358, CMake 3.22+ and Ninja.
The SDK helper can provision missing Android tools. Authenticate GitHub CLI
for Actions on a cache miss. From a developer command prompt at repository root.

```bat
msbuild Extensions\Encrypter\Encrypter.vcxproj /m /t:Build /p:Configuration="Run_Only Unicode" /p:Platform=Win32 /p:FusionRoot="C:\Steam\steamapps\common\Clickteam Fusion 2.5"
```

This builds the Windows runtime and editor, resolves the native dependencies
in [Encrypter.json](../_Script/Encrypter.json), validates both platform
packages, stages the runtime files, installs to FusionRoot and writes
`Extensions/Encrypter_Release.zip`. A test FusionRoot must have the
Extensions/Unicode and Data/Runtime/{Unicode,Android,iPhone} directories.
Standalone Release and Debug builds do not publish mobile packages.

The Android publisher produces one self-contained `Encrypter.zip`. It links
`libencrypter.so` against the same dynamic ABI 1 runtime as Fini and bundles
the matching libraries and notices. The [pin](../Android_Gradle/cmake/Encryption/runtime.json)
checks the native inputs and SHA-256 of each shared file from an installed
Fini package or the native cache. The `encryption-android` producer builds
the common dependency with OpenSSL 3.6.5 on a cache miss. Publication stops
if a bundled Fini runtime would overwrite a different shared file.

The iOS adapter is compiled in the exported project. The hosted
`encryption-ios` producer builds its shared dynamic XCFramework.
Both hosted dependencies use the standard NativeArtifacts resolver.

## Validation

From the repository root on a host with a JDK, CMake and OpenSSL development files.

```sh
cmake -S Extensions/Android_Gradle/app/src/main/cpp/Encrypter -B work/host -DCMAKE_BUILD_TYPE=Release
cmake --build work/host --parallel
python3 Extensions/Android_Gradle/tests/encrypter/run.py work/host work/host/common
python3 Extensions/Android_Gradle/tests/encrypter/packages.py Extensions/Encrypter/ToInstall/Files/Data/Runtime/Android
```

The JNI test uses the existing encrypted JPEG and a Win32 EncryptCore reference
digest covering nine input sizes and three passwords. It exercises same-file
transforms, bad input, provider streams, embedded files and Java I/O exceptions.
The mobile workflow builds the Android clients and checks the packaged
Objective-C++ source against all three Apple targets with an owned Fusion model.
A fresh Fusion export, app link and device run are separate checks.
