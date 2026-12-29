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
  and embedded sources. For sRGB ARGB_8888 bitmaps, the NDK locks the native
  rows and converts RGBA directly into the retained straight ARGB image.
  Other software formats and unavailable locks use getPixels. JSONC passes as bounded UTF-8 to the original C++ models.
* NeoPicRaster implements the shared renderer's software operations.
  Use 14 geometry fields for native draw flips. The optional last field is a
  bitmask (1 horizontal, 2 vertical). Older renderers and 13-field clients
  select a cached software variant. Scroll is subtracted once in both paths.
  The shared renderer also calculates the nine-slice rectangles.
  Rotation uses the common RotateFunction hotspot calculation. Filtered bitmap
  sampling interpolates in premultiplied space.
* A frame returns an image ID, source hotspot, positive scales, angle, bounds
  and tint. Native IDs are validated against the owning application. Each preload worker holds a global reference to its storage, attaches to
  the VM on the worker thread and drops the reference before detaching. Java
  dispatches completion events after the native call returns.
* NeoPicImage uses the Runtime CImage allocator, createTexture and destroy.
  Upload is deferred to displayRunObject. Native pixels become RGBA in a
  direct buffer using the Runtime premultiplication flag. Displays share a
  GPU lease while showing the same variant. The last detach releases an
  uploaded CImage. A borrowed snapshot stays with the native image ID. Context changes retire old leases before a new upload. GLRenderer
  receives the original shader and ink settings. A custom shader owns its
  own RGBA state.

## Mobile ACE coverage

Both adapters dispatch the Windows table of 10 conditions, 46 actions and
35 expressions. The publisher test compares the two adapters and the shared
switches with Main.cpp. Dispatch coverage alone does not establish pixel
or device parity.

* E12/E13 use Fusion's rh3Display origin and logical rh3Window dimensions.
  The normal Y mode accounts for half the scaled image height. Real mode
  adds only the scrolling origin. E15/E20 preserve the different Windows
  separator rules. A4 only refreshes an existing entry. It compares decoded
  pixels so embedded files and content URIs need no platform file hashes.
* A22 takes a sorted snapshot before C1. E16–18 report its current key,
  cumulative display references and priority. A13 and the editor flag enable
  C8. A12 can replace the loaded image with a live handle. E31/E32 describe
  the active load. Nested events restore the outer context. A nested erase
  or replacement wins. Event dispatch happens after returning from C++.
* A15 maps projective coordinates and the hotspot. A24 applies the two
  StackBlur passes to ARGB, including scaled processing and row subdivision.
  A32 uses Fusion COLORREF byte order. These actions publish local copies.
* A29/A31 save PNG or JPEG, with optional resizing. Relative names resolve
  under app files. Writable absolute paths and local file URLs are accepted.
  The Android adapter uses [Bitmap compression](https://developer.android.com/reference/android/graphics/Bitmap.CompressFormat)
  and replaces a local file only after successful encoding. Input-only
  assets, content URIs and network URLs are not output destinations.
* A30 captures the available logical frame synchronously. See the snapshot
  contract below. A11 uses the transformed C++ bitmap, Fusion image bank and CBkd2/addBackdrop2
  with frame coordinates, layer, obstacle and ink settings. The convenience
  addBackdrop is commented out in the tested exporter. The Runtime recreates
  the backdrop effect from the OI. Display-specific sampler overrides remain
  with the display. Verify scrolling, masks and capture orientation on device.
* E21 reports process PSS in MiB using [Debug.getPss](https://developer.android.com/reference/android/os/Debug#getPss()).
  E22/E34 query the active [OpenGL ES renderer](https://developer.android.com/reference/android/opengl/GLES20)
  as index 0. E23 estimates RGBA bytes of live NeoPic GPU textures, counted
  once per shared lease. The exporter exposes no DXGI budget or reservation
  query. E24/E25 return the Windows no-DXGI sentinel -1. Neither the estimate
  nor the process footprint measures global VRAM.

## Synchronous frame snapshots

Across exporters, Capture Frame Area publishes `_TempCapture` for the next
action in the same Fusion event. No action waits for a future display. The
Windows secondary surface, Android renderer and iOS frame RTT are different
sources. Their composition stages and pixel orientation require device tests.

On Android, `_DeLib.FusionFrameCapture` owns a Fusion CImage and has no NeoPic
dependency. Call `capture(width, height, filter)` on the Fusion GL thread. A null
result requests the caller's bitmap fallback. Otherwise borrow `texture()` for
drawing and call `close()` when done. The helper resolves the seven-argument
and older five-argument readFrameToTexture signatures once. ES1, legacy
exporters with a scaled copy rectangle and failed copies use readFramePixels.

NeoPic retains the snapshot while the native image is referenced, including
through a library. Straight display skips CPU transfer and texture upload.
The existing C++ ABI still reserves an ARGB buffer. JNI populates it on demand
for export, physical mirrors, pixel effects and backdrop creation. Drawing a
mirror on supported exporters borrows the original capture without a readback.
The first such read uses the saved texture, even if the scene has since changed.
Sampler variants have separate addressing state. Pause attempts to preserve
pending pixels before EGL teardown. Unexpected context loss without a CPU
copy can invalidate a snapshot. A new CPU pixel consumer must request the
captured pixels before accessing the raster buffer.

For device acceptance, capture asymmetric colored corners during a transition,
display the image immediately, then save it after the next scene change.
Compare corners, alpha, logical size, scrolling and filtering. Repeat with
non-unit viewport scale, library aliases, a replaced capture and pause/resume.
Use GPU tracing to verify the exporter's native copy path on the target device.

## Image and list exchange

Windows pointers are process and ABI specific. Mobile ACEs accept positive
app-scoped handles. E11 borrows a display or Lib texture, E32 borrows the
callback image, and A23 imports a live image. Invalid, foreign or expired
handles do nothing. A borrowed handle remains usable while its immutable
image has an owner. Do not persist it across restarts.

Other Android extensions can call NeoPicStorage.get(rh, MMFRuntime.inst)
and use publishImage(Bitmap), copyImage(id), publishList(String...) and
releaseHandle(id). Release an explicitly published handle after the action
returns. The selected list is copied before the worker starts. A18 takes
a list handle for preload and A27 takes one for the keep list. A zero handle
selects directory preload or clears the keep list, respectively. A26/A21
still accept pipe-separated strings without another extension. Raw native
addresses and unregistered handles from other plugins are unsupported.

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
isolation, reload, image exchange, nested events, snapshots and upload tokens. The Java fixture uses real Song and
9Slice files with simulated Android and GL calls. Separately, overlay the app/
payload on a fresh Fusion Gradle export, run :app:assembleDebug and compare
each APK library with the ZIP. Exporting a NeoPic MFA, checking a device's
first frame and reviewing Logcat remain separate validation steps.
