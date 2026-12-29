# Shared Android encryption runtime

`Android_Gradle/app/src/main/cpp/Encryption/CMakeLists.txt` defines the CMake
target `ofe_encryption`, which builds `libofe_encryption.so`. Its OpenSSL symbols
are private, and only Encryption_* functions are exported. The shared build cache
is `work/mobile-encryption/android/<ABI>` and is reused by plugin publishers.
The supplied Fini publisher builds/imports this common dependency, then links its
own libfini.so against it. It does not statically link encryption or libcrypto.

Fusion selects packages by extension. Each dependent extension must include
the runtime in its own ZIP. `OFEEncryption.zip` is an intermediate artifact
for native builds and caching. The publisher uses `runtime_files` to check
its ABI set, version, hashes, ELF headers and notices before copying the
libraries and notices directly into the plugin ZIP. Keep one matching copy
of `libofe_encryption.so` and `libc++_shared.so` per ABI under
`app/src/main/jniLibs`. The application can then load the same SONAME
when several extensions use the same dependency.

For development only, `--android-project` can also stage the shared files
in an existing export. It checks for conflicts before writing, leaves matching
files untouched and never changes Gradle templates. Fini, StringSplitter and
Encrypter bundle the runtime for direct APK export. NeoStr and NeoPic ship
a separate common ZIP. RunOnly checks existing installations before publishing
and keeps all four ABI libraries and their STL consistent across clients.

The C++ implementation remains in `_DeLib/Encryption`. Dependency preparation
uses `Extensions/_Script/Encryption/prepare_openssl.py`; no cipher is rewritten.
