# NeoStr for Android and iOS

Both adapters read the Win32 Unicode version 1 properties, then the UTF-16
string. The event numbers match `Main.h` (4 conditions, 35 actions and
45 expressions). The core works with Unicode scalar values. Fusion text offsets
and tag positions count UTF-16 units. A supplementary character occupies two
units and both address the same glyph.

## Rendering and icons

The mobile renderer uses OpenType files, HarfBuzz GPU 15.2.0 and OpenGL ES 3.
A layout query can run before Fusion creates the graphics context. On display
the adapter lends a Fusion texture, submits the pending frame and uses the
Runtime image renderer for the text and icons. Unchanged frames reuse the
finished texture. No alphabet or CJK atlas is generated at startup.

The two platforms use different system fonts. To reproduce a layout, embed
the same font on both platforms and select its family in the text. The Embed
Font action accepts a file or a local directory. A directory loads immediate
font files in sorted order. Encrypted files use the shared OFEEncryption ABI 1.
Fusion assets are resolved through the host. Use local filesystem paths for
directory enumeration.

Linking an Active uses its current animation and Fusion image bank. For an
object callback, supply the image bank handle in the parameter that would
contain a Windows surface pointer. The key and overwrite parameters still
control reuse. A desktop pointer has no meaning in a mobile process.
Text is cropped before scale and rotation. The current icon pass skips
fully hidden icons. A partially visible icon can extend past the scroll edge.

## Building and exporting

Visual Studio **Run_Only Unicode | Win32** invokes `_Script/NeoStr.bat` after
the Windows build. The publisher reads `_Script/NeoStr.json`, resolves native
dependencies through the shared Actions cache and stages all enabled platforms
before replacing the release ZIP. A failed dependency stops publication.
`--platform android` and `--platform ios` select a diagnostic build through
`_Script/NeoStr.py`. Use `--stage` to direct files to an isolated installer tree.

### Android

Use API 26 or later and an ES3 Fusion renderer. The client supports arm64-v8a,
armeabi-v7a, x86_64 and x86. The installed `NeoStr.zip` owns the event adapter,
JNI library and additive R8 rules. The separate `OFEEncryption.zip` owns the
shared encryption and C++ libraries. A verified earlier ABI 1 installation can
remain in place if its runtime hashes match the configuration and its C++ runtime
matches the current NDK.

Export an Android Studio project from Fusion. From its root, run the helper
included in the export before Gradle assembles the app.

```sh
python tools/neostr/android_runtime.py --archive "/path/to/Data/Runtime/Android/OFEEncryption.zip" --project .
```

The helper checks for conflicting copies before writing and can be rerun.
The repository publisher also accepts `--platform android --project <export>`
to check the exported client files and stage the dependency. Keep the client
and runtime archives from the same release together.

### iOS

Target iOS 17 or later, arm64 device or arm64 simulator. The hosted CMake
project builds two static archives from the shared core and HarfBuzz. The
Windows publisher adds the current Objective-C++ adapter and loader to
`NeoStr.ext`. The licensed exporter headers are supplied by the exported project.

After Fusion export, extract `OFEEncryption-iOS.zip` into the project's
`Frameworks` folder. Run the configurator from the export root.

```sh
python3 configure_neostr_export.py . --dry-run
python3 configure_neostr_export.py .
```

The configurator selects the library per SDK, adds one shared framework link
and embed phase, and keeps device signing and higher deployment targets.
Pass `--target <name>` if the project contains multiple app targets.
Build both destinations in Xcode before accepting an Apple release.

## Regression checks

From the repository root, run the SDK-independent tests.

```sh
python -B Extensions/Android_Gradle/tests/neostr/test_mobile.py
python -B Extensions/iOS/Fini/tests/test_ext_publisher.py
```

The package tests use synthetic archives. They exercise event coverage, archive
framing, shared library conflicts and repeated Xcode configuration. The Win32
test in `NeoStrRegression.cpp` also checks serialized field offsets at compile
time. Build `NeoStrRuntimeRegression.cpp` with assertions enabled, the shared
`NeoStrRuntime.cpp` and `NeoStrGLES3.cpp`, HarfBuzz and HarfBuzz GPU, the
Encryption C ABI, EGL and GLES 3. Pass a local OpenType font containing Latin
and CJK glyphs. The test covers layout before context creation, event reentry,
UTF-16 offsets, icon order, texture reuse and reconstruction, alpha coverage,
rotated trigger hit tests and destruction from a generated event.

For device validation, cold-start a real Fusion export in both alpha modes,
check the first frame and log, switch away and resume, then test partially
visible icons and custom effects. The Android pbuffer fixture has separate
instructions in `Android_Gradle/tests/neostr/README.md`.
