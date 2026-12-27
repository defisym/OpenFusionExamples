# NeoPic Android texture and renderer adapter

The V1 object entry point is Extensions.CRunNeoPic. The Windows payload is
28 bytes after extHeader. Android reads the size, Lib flag, keep-angle flag,
filter preference, memory limit, automatic cleanup and hotspot selector.
The Windows surface callback and the unused size threshold are reserved.

## Ownership and call path

* NeoPicStorage extends the existing FusionStorage for identifier NPIC. It
  owns one native application per CRunApp. Frame destruction removes the
  instance. Restart Application and exit dispose of its native application.
* The mobile C++ runtime uses the shared NeoPicLibraryRegistry with the exact Fusion
  oilName, NeoPicLibrary, NeoPicPicture, NeoPicTextureCache, NeoPicAnimation
  and NeoPicNineSlice. Each display has its own transform. Rematerializing a
  named Lib can reuse entries across frames. Slots retain live references.
* AndroidFiles and FusionInput open files, content URIs, assets
  and embedded sources. BitmapFactory supplies straight ARGB pixels through
  getPixels. JSONC passes as bounded UTF-8 to the original C++ models.
* NeoPicRaster implements the shared renderer's software operations.
  Its targets are CPU pixel buffers. NeoPicRenderer selects a cached flip,
  subtracts the window scroll once and calculates the nine-slice rectangles.
  Rotation uses the common RotateFunction hotspot calculation. Filtered bitmap
  sampling interpolates in premultiplied space.
* A frame returns an image ID, source hotspot, positive scales, angle, bounds
  and tint. Native IDs are validated against the owning application. Each preload worker holds a global reference to its storage, attaches to
  the VM on the worker thread and drops the reference before detaching. Java
  dispatches completion events after the native call returns.
* NeoPicImage uses the Runtime CImage allocator, createTexture and destroy.
  Upload is deferred to displayRunObject. Native pixels become RGBA in a
  direct buffer using the Runtime premultiplication flag. Displays share a
  GPU lease while showing the same variant. The last detach releases the
  CImage. Context changes retire old leases before a new upload. GLRenderer
  receives the original shader and ink settings. A custom shader owns its
  own RGBA state.

## Current coverage

Conditions 0, 2–7 and 9 cover display, transparency, Lib lookup and animation.
Actions 0–10, 14, 16–21, 25–28 and 33–45 cover loading, named libraries, transforms,
offsets, mosaics, animation and nine-slice. The update action reloads the named
asset. The Windows file-hash optimization is absent. Expressions cover image
geometry, filenames, relative names, library RAM estimates and animation state.
Other ACEs consume their arguments and return empty/zero or do nothing.
This stage excludes Windows vector pointers and surface callbacks,
backdrop/collision integration, blur, capture, file export,
transparent-color replacement and Windows GPU statistics. No Runtime class,
Gradle template, global shrinker rules or SDK binary is part of the package.

## Set Effect Image Param (Action 25)

Pass the Lib object, image path, decryption key and exact surface parameter
name, in that order. The display needs an active Fusion effect. The mobile
runtime resolves the original image through the named Lib, including preloads.
It keeps the bound version across reloads until the parameter is reassigned,
the effect changes or the display is destroyed. A failed lookup leaves the
previous binding intact. Use Action 25 again to pick up a reloaded image.

The adapter binds the extra CImages immediately before drawing. Fusion bank
images and NeoPic images share the effect's parameter order, starting at unit
1. The sprite uses unit 0. The repeat textures have their own GPU leases so
sampling cannot change the sprite's wrapping. Application.NeoPicEffect reads
the exporter's package-visible parameter table to detect a subsequent Fusion
image assignment. The adapter never changes the image bank.

## Encrypted input and preloading

A nonempty key selects the common OFEEncryption C ABI for images, animation
and nine-slice JSON, their source tiles and preloads. The Windows key is passed
as UTF-16LE. A failed read leaves the current image in place. Each named Lib
can run one preload at a time. Action 19 scans a folder, 26 uses a pipe-separated
list, and 21 appends protected names or clears them for an empty list. Action
20 cleans toward a requested MB threshold. Zero removes all eligible entries.
Completion event 0 fires on the owner or surviving peer after merging. A
concurrent manual load wins over a staged image. Directories support files
and assets. Explicit names also work when a directory cannot be enumerated.
Use direct reads for individual content URIs.

## Build and test

Run from the repository root. Initialize the pinned nlohmann submodule, set
JAVA_HOME to the JDK and ANDROID_SDK_ROOT to the SDK. The configuration at
Extensions/Android_Gradle/cmake/NeoPic/toolchain.json selects NDK r28c, API 26
and four ABIs. NeoPic uses the common shared C++ runtime and libofe_encryption. The publisher checks ELF machine, segment alignment,
shared dependencies and JNI exports. The staged ZIP contains just the owned
Java files, four libraries, consumer rules, license and manifest.

~~~powershell
python -B Extensions/_Script/NeoPic.py --encryption path/to/OFEEncryption.zip
cmake -S Extensions/Android_Gradle/app/src/main/cpp/Encryption -B work/crypto -A x64
cmake --build work/crypto --config Release
$env:PATH="$PWD/work/crypto/Release;"+$env:PATH
cmake -S Extensions/Android_Gradle/cmake/NeoPic -B work/neopic-host -A x64 "-DOFE_ENCRYPTION_LIBRARY=$PWD/work/crypto/Release/ofe_encryption.lib"
cmake --build work/neopic-host --config Release
ctest --test-dir work/neopic-host -C Release --output-on-failure
python -B Extensions/Android_Gradle/tests/neopic/run.py --library work/neopic-host/Release --encryption work/crypto/Release/ofe_encryption.dll --android-jar "$env:ANDROID_SDK_ROOT/platforms/android-36/android.jar"
python -B Extensions/Android_Gradle/tests/object_helpers/run.py
~~~

The default publisher output is Extensions/NeoPic/ToInstall/Files/Data/Runtime/Android/NeoPic.zip.
OFEEncryption.zip is staged next to NeoPic.zip. The Fusion exporter does not
automatically select this dependency. Install it once into the exported project
with the following command from the root of the extracted release. It validates
every shared library before copying.

~~~powershell
python -B Help/NeoPic/android_runtime.py --archive Data/Runtime/Android/OFEEncryption.zip --project path/to/export
~~~

Run_Only Unicode adds --fusion and --release to publish both mobile platforms. For an isolated check use --output and optionally --fusion pointing to
a scratch Fusion root with Data/Runtime/Android. A separate Git worktree can
pass --json-root pointing to the _3rdLib directory of the same pinned checkout.

The native tests check pixels, JNI ownership, exception propagation, named Lib
isolation, reload and upload tokens. The Java fixture uses real Song and
9Slice files with simulated Android and GL calls. Separately, overlay the app/
payload on a fresh Fusion Gradle export, run :app:assembleDebug and compare
each APK library with the ZIP. Exporting a NeoPic MFA, checking a device's
first frame and reviewing Logcat remain separate validation steps.
