# Encrypter

Encrypter reads and writes the existing Win32 Fusion asset format. Both actions
run synchronously. It has no properties, conditions, expressions or completion events.

| ID | Action | Parameter 0 | Parameter 1 | Parameter 2 |
| --- | --- | --- | --- | --- |
| 0 | Encrypt | Source filename | Destination filename | Key string |
| 1 | Decrypt | Source filename | Destination filename | Key string |

Use the same key for both actions. An empty string uses the Windows default.
The mobile adapters call the shared OFEEncryption C API with UTF-16LE text
and the Win32 seed width, including on 64-bit devices. This format exists for
asset compatibility. It does not authenticate the file or validate the key.

For a first test, add `Src_Pic.jpg` from the example as a binary resource,
encrypt it to `picture.dat`, then decrypt that to `picture.jpg` with the same
key. Use writable names in application storage. Windows drive paths may need
to be changed in an existing MFA.

Mobile actions use a temporary file, so source and destination can be the
same local file. Allow space for the output. A missing input, failed transform
or failed local write leaves the destination unchanged. Large files can block
the event loop until the action returns.

## Android

Relative output paths use the application files directory. Sources can be
local files, Fusion resources, assets or readable content URIs. A writable
content URI is updated only after the transform succeeds. The provider
controls the final copy and cannot guarantee atomic replacement.

The Android runtime requires API 26 or newer. Install the release into the
Fusion directory and export the APK or AAB directly. The only Android package
needed for Encrypter is `Data/Runtime/Android/Encrypter.zip`. It includes the
Java adapter, JNI rules, notices and all three native libraries for armeabi-v7a,
arm64-v8a, x86 and x86_64. No post-export copy or installer is required.

When using Fini in the same app, keep both extensions on matching versions
of `libofe_encryption.so` and `libc++_shared.so`. Fusion extracts them to
the same paths, leaving one copy per ABI in the app.

## iOS

The minimum deployment target is iOS 17. Device arm64 and simulator arm64
and x86_64 are included. Relative files use Fusion's Documents location.
The adapter also accepts embedded resources and accessible file URLs.

After each Fusion export, run the following in the exported directory on macOS.

```sh
python3 configure_encrypter_export.py .
```

Use `--target MyApp` for a project with multiple applications, or `--dry-run`
to check whether a change is required. This registers the Objective-C++ source
when necessary and links, embeds and signs the shared OFEEncryption framework.
Keep the exported Frameworks and OFEEncrypter directories with the project.
