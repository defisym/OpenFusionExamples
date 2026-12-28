# Fini on iOS

## Release and export

The [Windows RunOnly build](../../Android_Gradle/Fini-JNI.md) resolves
the shared OFEEncryption XCFramework through NativeArtifacts and creates
`Data/Runtime/iPhone/Fini.ext` with the shared Fusion codec. The Apple dependency
uses iOS 17+, arm64 device, and arm64 and x86_64 simulator slices. Its dynamic
framework owns OpenSSL. The export carries the original IniCore and IniStorage
headers, their dependencies, and the Objective-C++ adapter. Compilation against
the licensed Runtime happens in the exported project. Adapter edits do not
invalidate the shared native framework.

After Fusion exports, close Xcode and run this from the export root:

```sh
python3 configure_fini_export.py .
```

Use `--dry-run` to inspect project edits and `--target` to select an app.
The configurator adds a missing adapter reference, sets C++20 and manual
reference counting for that file, links zlib and libc++, and links and embeds
one signed OFEEncryption framework. Verify the signing team, build the app,
and check encrypted save/load and application restart on a device.
The CI compile check uses owned declarations. Only a real export can validate
the installed Runtime ABI and final app link.

## Optional developer Xcode project

This is an owned, standalone Xcode project. Generation does not require Xcode.
It reuses the existing C++ INI/encryption/codecs through CRunFini.mm and contains
no licensed exporter Runtime sources or Windows crypto binaries.

1. Keep this directory in its repository location: `Extensions/iOS/Fini`.
2. On your Mac, configure your licensed Fusion export and target OpenSSL:

   ```sh
   python3 Extensions/iOS/Fini/generate_project.py \
     --runtime "/path/to/Fusion-export"
   open Extensions/iOS/Fini/Fini.xcodeproj
   ```

   The export must contain `Classes/Extensions/CRunExtension.h`. OpenSSL prefixes
   must be `iphoneos-arm64`, `iphonesimulator-arm64`, `iphonesimulator-x86_64`,
   each containing `include/openssl/evp.h` and `lib/libcrypto.a`. If omitted, the
   common runtime builds these prefixes from pinned source. Supply iOS-built
   OpenSSL 3, not a macOS/Homebrew or Windows library. The shared runtime
   dependency builder can download and verify the pinned source; SDK sources are
   always supplied locally.
   Paths are saved in ignored `Config/Local.xcconfig`. You can edit that file
   directly instead. No signing identity is needed to build the library.
3. Select scheme **FiniXCFramework**, then Product > Build. It compiles all three
   slices, combines the simulator architectures and produces
   `work/fini-ios/Fini.xcframework` containing only the adapter. The common module
   independently produces `work/mobile-encryption/ios/OFEEncryption.xcframework`,
   a dynamic framework containing the shared encryption implementation.
   Output and errors are recorded in `work/fini-ios/publisher.log`.
4. Add both XCFrameworks to your exported app. Embed & Sign **OFEEncryption once**
   for all dependent plugins; do not embed copies per plugin. Link Foundation, libc++ and
   libz. Use `-ObjC` to retain the CRunFini class. The supplied
   `Config/FiniConsumer.xcconfig` records the consumer flags; merge them with the
   app's existing settings. Select your signing team in the app project when
   running a device build.

The **Fini** scheme is an ordinary static-library target useful for compiling
and debugging just the adapter for the selected device/simulator architecture.
Its `libFini.a` does not include encryption or libcrypto; **FiniXCFramework**
builds the client library and the separate common runtime. The project targets iOS 17+ for the reused C++20
library facilities. It is intended for Xcode 15+ with the corresponding SDK.

The standalone project also supports the previous precompiled adapter handoff
for local testing with `python Extensions/_Script/Fini.py --ios-only`. This path
does not produce the release ZIP. Keep SDK files and local exports private.
