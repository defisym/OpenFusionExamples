# File access at the Fusion event boundary

For mobile games with a release directory, see [Packaging game files](FileSystem.md).
The optional package index is shared by extensions through the same adapters.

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
* Resolve an auto-save destination when handling the event. Use the same
  location for subsequent reads before falling back to packaged resources.
  writeAll reports write and close failures. It does not provide atomic replace.
* AndroidFiles opens local files, Android providers, assets and FusionInput
  streams. Readers that need a seekable path may acquire a FileAccess lease.
  Scope a store to the application and keep each lease until its decoder closes.
  Use a cache identity that distinguishes transformations. Erasing invalidates
  future lookups immediately without deleting active files. Provider URIs are
  read inputs, not ordinary file destinations.
* iOS/Files/FusionFiles.h resolves sandbox overrides and delegates embedded
  resources to CRunApp. Use it in Objective-C++ after importing CRunApp.

Run the Encryption CMake project with ENCRYPTION_BUILD_TESTS=ON and run CTest.
For the JVM test compile Android_Gradle/app/src/main/java/_DeLib/FileAccess.java
and Android_Gradle/tests/files/FileAccessTest.java with javac -d followed by
a temporary classes directory, then run FileAccessTest from that classpath.

Include EventFiles.h only at the event boundary. On Windows its two constexpr
functions preserve the caller's pointer, including URLs and UNC names. No
resource manager, filesystem lookup or stream is required. Android resolves
names in Java before JNI. iOS events pass the Fusion app to the Objective-C++
overloads. FileAccess.h remains available separately for explicit stream I/O.
