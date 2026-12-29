# Packaging game files

Keep relative paths such as `settings\settings.ini` in Fusion events. Extensions
using [FileAccess](FileAccess.md) resolve these names at the platform boundary.
No initialization event or extra Fusion object is required. The stock File
and Array objects still use their own implementations. Windows continues to
pass event paths through unchanged.

## Staging a game

Start with a clean distribution tree, after any per-file encryption. Review
the allowlist in [avg-files.json](../_Script/examples/avg-files.json).
The packager copies the selected bytes unchanged, including every file under
selected directories. Keep personal settings, player saves and development
files out of the input. Run from the repository root with a fresh output
directory outside the input tree.

```sh
python Extensions/_Script/PackageFiles.py path/to/release Extensions/_Script/examples/avg-files.json work/game-android --platform android
python Extensions/_Script/PackageFiles.py path/to/release Extensions/_Script/examples/avg-files.json work/game-ios --platform ios
```

| Rule | Input | Runtime behavior |
| --- | --- | --- |
| `resources` | List of files or directory trees | Read from the package. Writes are denied. |
| `defaults` | Map of logical name to seed file | Read the seed until the first save. Writes go to app storage. Removing the override restores the seed. |
| `writable` | List of directories | Allow new files in app storage, including nested save slots. No input files are selected by this rule. |

A declared file takes priority over a writable parent. For example,
`savings/_Global/Data_Template.sav` stays read-only while
`savings/Slot1/Main.sav` can be created. Requesting a write destination can
create parent directories. It leaves the seed untouched and creates no file.

### Android

Use extensions built with the current shared Java helpers. Merge the staged
`app/` tree into the exported Gradle project once per game, preserving its
existing files. Replace stale OFE content on a fresh export. The stage includes
`app/src/main/assets/ofe/`, `app/src/main/jniLibs/<abi>/libofefiles.so` and
`app/libs/OFEFiles-rules.jar`. The build reuses the repository's Android
SDK/NDK discovery and checks four API 21 ABIs, ELF alignment and JNI exports.
Each library uses static libc++. The runtime opens the index lazily through
AssetManager. A present index requires the matching library. The script
does not build an APK or set up Play Asset Delivery.

### iOS

Add the staged `ofe` folder to the app's bundle resources, keeping the directory
hierarchy. Verify that `ofe/files.tsv` and `ofe/content/` exist under the
main bundle's resource path. Rebuild precompiled consumers such as Fini with
the updated adapter. FFmpeg's export includes both shared headers for its
Objective-C++ source. The file component requires no separate Apple library.

## Extension integration

* Use `AndroidFiles.input` and `writePath` for documents, or `MediaSource` for
  readers needing local paths. A read-only destination is the empty string.
  `fileInfo` returns the indexed logical spelling and the package digest, with
  an empty digest for user files. `listFiles` returns recursive logical names.
  Both return null when there is no matching file or directory in the mount.
* Use `ofe::apple::read`, `localPath` and `writePath` in Objective-C++.
  A read-only destination is nil. `ofe::apple::package(app)` exposes the
  catalog for listing and queries.
* [FileSystem.h](FileSystem.h) contains the shared C++17 resolution rules.
  [PackageIO.h](PackageIO.h) adds `openRead` with an asset opener and a
  small-document copy helper for [FileAccess.h](FileAccess.h) consumers.
  Keep streams, decoder leases and physical paths inside extensions.

The generated UTF-8, LF-delimited `ofe/files.tsv` maps logical names to stable
ASCII asset names. Its MD5 strings support legacy version comparisons on the
stored bytes. They provide no authenticity checks. The index records no
digest for a modified user file. Lookup accepts either slash, normalizes dot
components within the root, and folds ASCII case for indexed paths. An exact
file wins over an omitted extension. Ambiguous stems require the extension.
Preserve the spelling of new files below writable roots on case-sensitive
systems.

With no index, absolute paths, URLs and ordinary relative names continue to
use the existing adapters. With an index, absolute paths, URLs and names
outside managed roots still use those adapters. A missing file under a
managed root cannot silently fall back to a same-named Fusion resource.

## Verification

Set `JAVA_HOME` to a JDK and make CMake available. The tests exercise C++,
the host JNI library, Android Java with a test context, and the Apple
adapter on macOS. Pass `--android-jar` with an SDK platform jar to compile
against Android APIs. The optional second command also checks the staged
file digests and lookups.

```sh
python Extensions/Android_Gradle/tests/files/run.py --build work/files
python Extensions/Android_Gradle/tests/files/run.py --build work/files --assets work/game-android/app/src/main/assets
```
