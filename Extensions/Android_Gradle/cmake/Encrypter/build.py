"""Build the Fusion Encrypter JNI client with the shared Android runtime."""
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

EXT = Path(__file__).resolve().parents[3]
ANDROID = EXT / 'Android_Gradle'
sys.path[:0] = [str(EXT / '_Script'), str(ANDROID / 'cmake/Encryption')]
import AndroidNative
import FiniNativeTools
import android_runtime
import prebuilt

JAVA = ('Extensions/CRunEncrypter.java', '_DeLib/AndroidFiles.java',
        '_DeLib/FileAccess.java', '_DeLib/FusionInput.java')
CLIENT = 'libencrypter.so'
COMMON = 'libofe_encryption.so'
STL = 'libc++_shared.so'
NOTICES = (*android_runtime.NOTICES, 'licenses/NDK-TOOLCHAIN-NOTICE.txt')


def run(command):
    print('+', *command, flush=True)
    subprocess.run(command, stdin=subprocess.DEVNULL, check=True)


def check_native(llvm, abi, client, shared):
    machine = AndroidNative.ABIS[abi][1]
    needed = AndroidNative.check_elf(client, llvm/'llvm-readelf', machine)
    if COMMON not in needed or 'libcrypto.so' in needed:
        raise ValueError(f'Incorrect Encryption linkage for {abi}: {needed}')
    for path in (shared/COMMON, shared/STL):
        AndroidNative.check_elf(path, llvm/'llvm-readelf', machine)

    dynamic = subprocess.check_output([llvm/'llvm-readelf', '-d', shared/COMMON], text=True)
    if '(SONAME)' not in dynamic or '[' + COMMON + ']' not in dynamic:
        raise ValueError('Unexpected Android Encryption SONAME')

    def symbols(path, kind):
        output = subprocess.check_output([llvm/'llvm-nm', '-D', kind, path], text=True)
        return {line.split()[-1] for line in output.splitlines() if line.strip()}

    exports = symbols(client, '--defined-only')
    imports = symbols(client, '--undefined-only')
    common = symbols(shared/COMMON, '--defined-only')
    required = {'Encryption_DeriveKeyAndIv', 'Encryption_EncryptReader', 'Encryption_DecryptReader'}
    if (not required <= imports or not required <= common
            or 'Java_Extensions_CRunEncrypter_transform' not in exports
            or any(name.startswith('Encryption_') for name in exports)
            or any(name.startswith('EVP_') for name in exports | imports | common)):
        raise ValueError('Invalid Encrypter ABI for ' + abi)


def shared_libraries(abis):
    return {f'app/src/main/jniLibs/{abi}/{lib}' for abi in abis for lib in android_runtime.LIBRARIES}


def check_compatibility(client, fini):
    """Both Fusion ZIPs may be extracted into the same directory, in either order."""
    if not fini.is_file():
        return
    with zipfile.ZipFile(fini) as other, zipfile.ZipFile(client) as archive:
        names = other.namelist()
        manifest = json.loads(other.read('Fini-manifest.json')) if 'Fini-manifest.json' in names else {}
        bundled = manifest.get('bundled', [])
        shared = shared_libraries(android_runtime.ABIS)
        if not shared.intersection(names) and not any(x.startswith('OFEEncryption/') for x in bundled):
            return  # Older Fini packages did not include the common runtime.
        if 'OFEEncryption/1' not in bundled:
            raise ValueError('Incompatible Fini encryption runtime: ' + str(fini))
        for name in sorted(shared | set(names).intersection(archive.namelist())):
            if names.count(name) != 1:
                raise ValueError('Missing or duplicate file in Fini.zip: ' + name)
            if prebuilt.content(name, other.read(name)) != prebuilt.content(name, archive.read(name)):
                raise ValueError('Conflicting file in Fini.zip: ' + name)


def stage_shared(work, payload, abis):
    if set(payload) != shared_libraries(abis).union(NOTICES) or not all(payload.values()):
        raise ValueError('Incomplete or unexpected shared runtime files')
    shared = {}
    for abi in abis:
        libraries = {lib: payload[f'app/src/main/jniLibs/{abi}/{lib}'] for lib in android_runtime.LIBRARIES}
        key = hashlib.sha256(b''.join(libraries.values())).hexdigest()
        directory = work/'mobile-encryption/prebuilt'/key/abi
        directory.mkdir(parents=True, exist_ok=True)
        for lib, data in libraries.items():
            android_runtime.validate_elf_bytes(data, abi, lib)
            path = directory/lib
            if not path.is_file() or path.read_bytes() != data:
                with tempfile.NamedTemporaryFile(dir=directory, delete=False) as tmp:
                    tmp.write(data)
                Path(tmp.name).replace(path)
        shared[abi] = directory
    return shared


def package(folder, runtime, config):
    folder.mkdir(parents=True, exist_ok=True)
    abis = config['abis']
    if sorted(abis) != sorted(android_runtime.ABIS):
        raise ValueError('Incomplete release ABI set')
    tools = FiniNativeTools.prepare(EXT.parent, config, run)
    ndk, cmake, ninja = (tools[k] for k in ('ndk', 'cmake', 'ninja'))
    revision = next((line.split('=', 1)[1].strip()
                     for line in (ndk/'source.properties').read_text().splitlines()
                     if line.startswith('Pkg.Revision')), None)
    if revision != config['ndk']:
        raise ValueError('Use Android NDK ' + config['ndk'])
    llvm = next((ndk/'toolchains/llvm/prebuilt').iterdir())/'bin'
    api = config['native_api']
    work = EXT.parent/'work'
    shared = stage_shared(work, runtime, abis)
    payload = dict(runtime)
    for name in JAVA:
        payload['app/src/main/java/'+name] = (ANDROID/'app/src/main/java'/name).read_bytes()
    rules = io.BytesIO()
    with zipfile.ZipFile(rules, 'w') as jar:
        jar.writestr('META-INF/proguard/Encrypter.pro',
                     '-keep class Extensions.CRunEncrypter { *; }\n')
    payload['app/libs/Encrypter-JNI-rules.jar'] = rules.getvalue()
    for abi in abis:
        build = work/'encrypter-android'/abi
        run([cmake, '-S', ANDROID/'app/src/main/cpp/Encrypter', '-B', build, '-G', 'Ninja',
             f'-DCMAKE_MAKE_PROGRAM={ninja}',
             f'-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake',
             f'-DANDROID_ABI={abi}', f'-DANDROID_PLATFORM=android-{api}',
             '-DANDROID_STL=c++_shared', '-DCMAKE_BUILD_TYPE=Release',
             f'-DOFE_ENCRYPTION_LIBRARY={shared[abi]/COMMON}'])
        run([cmake, '--build', build, '--parallel'])
        client = build/CLIENT
        stripped = build/'stage'/CLIENT
        stripped.parent.mkdir(exist_ok=True)
        run([llvm/'llvm-strip', '--strip-unneeded', '-o', stripped, client])
        check_native(llvm, abi, stripped, shared[abi])
        payload[f'app/src/main/jniLibs/{abi}/{CLIENT}'] = stripped.read_bytes()

    manifest = {'extension': 'Encrypter', 'artifactKind': 'runtime',
                'bundled': ['OFEEncryption/1'], 'nativeAPI': api, 'abis': abis,
                'sha256': {p: hashlib.sha256(data).hexdigest() for p, data in payload.items()}}
    payload['Encrypter-manifest.json'] = json.dumps(manifest, indent=2).encode()
    client = folder/'Encrypter.zip'
    with zipfile.ZipFile(client, 'w', zipfile.ZIP_DEFLATED) as archive:
        for name, data in payload.items():
            archive.writestr(name, data)
    with zipfile.ZipFile(client) as archive:
        if sorted(archive.namelist()) != sorted(payload) or any(
                archive.read(name) != data for name, data in payload.items()):
            raise ValueError('Encrypter Android ZIP mismatch')
    return client
