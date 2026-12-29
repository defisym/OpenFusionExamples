# ReadMe

This object is a string splitter base on C++ regex

for more information, please check the [Help File](https://github.com/defisym/OpenFusionExamples/blob/master/Extensions/StringSplitter/ToInstall/Files/Help/StringSplitter/StringSplitter.md)

## Mobile build and verification

The Windows, Android and iOS adapters share `_DeLib/Split.cpp`, Boost.Regex
1.90 and the cache and replacement functions in `Definition.h`. `SPLIT_NO_FILE`
omits only the legacy file facade. `Events.h` maps mobile event parameters to
those C++ methods. The Runtime supplies bytes from Fusion assets, local paths
and platform file providers. Decryption calls the shared OFEEncryption ABI.
No exporter sources are distributed.

Use the licensed Windows SDK in `Inc` and `Extensions/Lib`, VS v143, Python 3,
GitHub CLI and `ANDROID_HOME`. Run the following from the repository root.

```powershell
MSBuild Extensions/StringSplitter/StringSplitter.vcxproj /p:Platform=Win32 "/p:Configuration=Run_Only Unicode" "/p:FusionRoot=C:\Steam\steamapps\common\Clickteam Fusion 2.5"
python Extensions/StringSplitter/tests/package.py
```

The publisher creates `Extensions/StringSplitter_Release.zip`. It checks
pinned Android runtime inputs and files and uses NativeArtifacts on a cache
miss. Set `OFE_NATIVE_CACHE` to override the native artifact cache. Android
builds the client with NDK r28c for API 26, armeabi-v7a, arm64-v8a, x86 and
x86_64. The client ZIP contains the shared runtime and STL for every ABI and
keeps the default Gradle templates. The iOS package uses the verified
OFEEncryption XCFramework and compiles the parser within the exported project.
Run the included `configure_stringsplitter_export.py` on the project directory
after export. The deployment floor is iOS 17, with arm64 device and arm64/x86_64
simulator slices. Export and device testing require the actual Fusion Runtime.

For Linux host tests with Java 21, CMake and OpenSSL development headers:

```sh
cmake -S Extensions/StringSplitter/tests -B work/tests
cmake --build work/tests
ctest --test-dir work/tests --output-on-failure
cmake -S Extensions/Android_Gradle/app/src/main/cpp/StringSplitter -B work/jni
cmake --build work/jni
python3 Extensions/Android_Gradle/tests/stringsplitter/run.py work/jni work/jni/common/libofe_encryption.so
python3 Extensions/iOS/StringSplitter/tests/test_configure.py
```

On macOS with Xcode, run `python3 Extensions/iOS/StringSplitter/tests/compile_export.py path/to/StringSplitter.ext`
to compile the decoded Objective-C++ source against the owned test declarations
and check imported symbols for each slice. The API uses the Windows `Main.cpp`
tables without renumbering. Resolve expression 20 with
`_DeLib.StringListRef.resolve(ho, ref)` or `OFEResolveStringList(ho, ref)`.
Both return a snapshot or null for a stale owner. The PNG extraction example
includes repeated matches.
