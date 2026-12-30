# File access at the Fusion event boundary

For mobile games with a release directory, see [Packaging game files](FileSystem.md).
The mobile adapters open staged files by their relative paths.

Keep ordinary Windows paths and supported playback URLs on their native paths.
Resolve sandbox names, assets and provider handles in the platform adapter.
Pass a native path, bytes or an owned random-access source to C++.

* FileAccess.h has no Fusion, crypto or FFmpeg dependency. Use openRead for a
  local file, MemorySource for a byte range and readAll for small documents.
  A borrowed range must live through every read. Supply a shared lifetime token
  when a decoder may outlive the original owner.
* RandomAccessSource has a stable 64-bit size and concurrent positional reads.
  read_at may return short counts. Zero before EOF is an error. Reader::clone
  starts at zero with independent position. Decryption and AVIO errors belong
  to their respective consumers.
* Store a logical name and key for auto-save. Resolve the input on read and
  the output independently when the document writer actually runs.
  writeAll reports write and close failures. It does not provide atomic replace.

## Mobile adapters

AndroidFiles.java and iOS/Files/AppleFiles.h use the same operation names.
Apple functions live in `ofe::apple`. Call `read` for data and `localPath`
when a decoder can use an existing file directly.

| Operation | Android | Apple |
| --- | --- | --- |
| `localPath` | Existing file path or null, including null for APK assets | Existing file path or nil, including nil for security-scoped inputs |
| `write` | `AndroidFiles.write(context, name, writer)` | `ofe::apple::write(app, name, writer)` |
| `read` | Caller closes the returned InputStream | Returns NSData or nil |
| `list` | AndroidFiles.list(context, directory, recursive) returns String[] | ofe::apple::list(app, directory, recursive) returns NSArray<NSString*>* |
| `openFusion` | Wrap CRunApp.openHFile and close its HFile with the stream | Delegate to CRunApp.loadResourceData |

Use `list` for a named game directory such as `data/fonts`. Pass false for
direct files or true to include descendants. Results are sorted logical file
paths with forward slashes, suitable for `read`. A private copy and its
packaged original have one entry. Missing directories return an empty array.
External paths, provider URLs and Fusion's embedded file table remain the
caller's responsibility. The adapters scan private storage once on migration or index recovery.

The synchronous writer receives the resolved physical path. Return true only
after closing the file successfully. The adapter records the logical name
only after success and an existing regular file. A failed callback does not
roll back changes to the bytes. Callers needing atomic replacement must write
a temporary file and replace the destination before returning.

The private index skips private file checks for packaged assets. A stale index
entry falls back to the original asset. Writes to game paths create private directories.
A missing local path alone does not rule out reading
through the adapter.

On Android, readers that need a seekable path may acquire a FileAccess lease.
Scope a store to the application and keep each lease until its decoder closes.
Use a cache identity that distinguishes transformations. Erasing invalidates
future lookups immediately without deleting active files. Provider URIs are
read inputs only.

## Verification

Run the Encryption CMake project with ENCRYPTION_BUILD_TESTS=ON and run CTest.
For the JVM test compile Android_Gradle/app/src/main/java/_DeLib/FileAccess.java
and Android_Gradle/tests/files/FileAccessTest.java with javac -d followed by
a temporary classes directory, then run FileAccessTest from that classpath.

Include EventFiles.h only at the event boundary. On Windows its two constexpr
functions preserve the caller's pointer, including URLs and UNC names. No
resource manager, filesystem lookup or stream is required. Android resolves
names in Java before JNI. iOS events pass the Fusion app to the Objective-C++
overloads. FileAccess.h remains available separately for explicit stream I/O.
