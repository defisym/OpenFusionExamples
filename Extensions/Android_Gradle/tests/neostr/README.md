# NeoStr Android texture test

This is an offscreen integration test of the Android graphics boundary. It
does not install an APK or implement Fusion actions, conditions or expressions.

- `NeoStrCore` measures and lays out a string via `NeoStrRendererOpenType`.
  The fixture uses Noto Sans CJK from the device and one icon.
- On the GL thread, `NeoStrTexture.prepare` flushes Fusion and allocates a
  real `Banks.CImage` when the size changes. It lends its texture name for
  the duration of `NeoStrGLES3::SubmitToTexture`. Keep the Java target and
  native sink on the same context. Release them before changing contexts.
- The image has its vertical flip set because Fusion and an offscreen GL
  framebuffer use opposite Y origins. The alpha mode comes from the runtime.
  A straight-alpha project needs a GPU conversion after blending. Changing
  only the image's premultiplication flag did not correct a second alpha
  multiplication in the tested ES3 runtime.
- Java presents text and the icon with separate Fusion `renderImage` calls.
  Only the test reads the final screen for assertions. A real object must
  also apply the object's transforms, effects and scrolling to the result.

## Running locally

Use a trusted arm64 Android device with GLES 3, Android 10 or later, and
`/system/fonts/NotoSansCJK-Regular.ttc`. The test uses ADB and a temporary
shell process on that device. Use an existing local Fusion Android export
built with the debug variant. It must include the runtime's compiled Java
classes, ES shader resources and arm64 native libraries. Do not redistribute
the export, temporary JAR or runtime libraries.

Set `JAVA_HOME` to JDK 21 and `ANDROID_HOME` to the SDK with platform 36,
build tools 36.1.0 and platform tools. Use the HarfBuzz 15.2.0 sources and
static Android libraries built with GPU support. For example, from this
directory in a shell with CMake and Ninja on PATH, run the following.

~~~sh
cmake -S "$HB" -B "$HB_BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21 \
  -DHB_BUILD_GPU=ON -DHB_BUILD_GPU_DEMO=OFF -DHB_BUILD_SUBSET=OFF \
  -DHB_BUILD_RASTER=OFF -DHB_BUILD_VECTOR=OFF -DBUILD_SHARED_LIBS=OFF
cmake --build "$HB_BUILD"
python run.py --app "$EXPORT/app" --serial "$SERIAL" --ndk "$NDK" \
  --hb-source "$HB" --hb-build "$HB_BUILD" --output "$OUTPUT"
~~~

Use `--boost` for an external Boost include root. The script writes two
preview PNGs and compares them. It checks 64, 128 and 255 alpha, neutral
edges, orientation, texture reuse, resize, draw framebuffer restoration and
a native icon. The default test layout is untransformed. The JNI fixture
uses a short-lived renderer for isolation. An application should retain the
renderer and its font references across frames.

The host supplies an EGL pbuffer, minimal Activity settings and a shader
resource loader. It invokes the export's ESx renderer initialization without
starting an Activity. A changed exporter may require updating these fixture
bindings. This test cannot establish first-frame behavior in an exported
APK, lifecycle recovery, full Runtime event dispatch or package compatibility.
