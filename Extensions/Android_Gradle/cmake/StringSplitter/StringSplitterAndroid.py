"""Build the four JNI clients locally against the common runtime."""
from pathlib import Path
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import zipfile

ANDROID = Path(__file__).resolve().parents[2]
EXT = ANDROID.parent
sys.path[:0] = [str(EXT/'_Script'), str(ANDROID/'cmake/Encryption')]
import AndroidNative
import FindTheWay
import PackageExtension
import android_runtime as encryption
import prebuilt
import NativeArtifacts

MAIN = ANDROID/'app/src/main'
JAVA = ('Extensions/CRunStringSplitter.java', '_DeLib/StringListRef.java', '_DeLib/FusionStorage.java',
        '_DeLib/AndroidFiles.java', '_DeLib/FileAccess.java', '_DeLib/FusionInput.java')
BUILD = ANDROID/'_NativeBuild/StringSplitter'
RULES = 'app/libs/StringSplitter-JNI-rules.jar'
ABI = tuple(encryption.ABIS)
API = 26
CONFIG = dict(abis=ABI, ndk=FindTheWay.NDK_VERSION, cmake=FindTheWay.CMAKE_VERSION, native_api=API)
LIB = 'libstringsplitter.so'


def run(cmd):
    subprocess.run(list(map(str, cmd)), check=True, stdin=subprocess.DEVNULL)


def runtime(cache, installed):
    shared = prebuilt.find(CONFIG, cache, installed)
    if shared is None:
        artifact = NativeArtifacts.resolve('encryption-android', cache)
        shared = prebuilt.select(artifact/'OFEEncryption.zip', installed, ABI, 'StringSplitter')
    return shared


def build(shared):
    ndk, cmake, ninja = AndroidNative.native_tools()
    host = next((ndk/'toolchains/llvm/prebuilt').iterdir())
    suffix = '.exe' if os.name == 'nt' else ''
    strip = host/'bin'/('llvm-strip'+suffix)
    reader = host/'bin'/('llvm-readelf'+suffix)
    exports = host/'bin'/('llvm-nm'+suffix)
    clients = {}
    for abi in ABI:
        folder = BUILD/abi
        folder.mkdir(parents=True, exist_ok=True)
        for name in encryption.LIBRARIES:
            binary = folder/name
            data = shared[f'app/src/main/jniLibs/{abi}/{name}']
            encryption.validate_elf_bytes(data, abi, name)
            if not binary.exists() or binary.read_bytes() != data:
                binary.write_bytes(data)
        exported = subprocess.check_output([exports, '-D', '--defined-only', folder/'libofe_encryption.so'], text=True)
        if 'EVP_' in exported or any(symbol not in exported for symbol in ('Encryption_DeriveKeyAndIv','Encryption_DecryptBuffer')):
            raise ValueError('Invalid shared encryption exports for '+abi)
        run([cmake, '-S', MAIN/'cpp/StringSplitter', '-B', folder, '-G', 'Ninja',
             '-DCMAKE_MAKE_PROGRAM='+ninja.as_posix(),
             '-DCMAKE_TOOLCHAIN_FILE='+(ndk/'build/cmake/android.toolchain.cmake').as_posix(),
             '-DANDROID_ABI='+abi, f'-DANDROID_PLATFORM=android-{API}', '-DANDROID_STL=c++_shared',
             '-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON', '-DCMAKE_BUILD_TYPE=Release',
             '-DOFE_ENCRYPTION_LIBRARY='+(folder/'libofe_encryption.so').as_posix()])
        run([cmake, '--build', folder, '--parallel'])
        binary = folder/LIB
        deps = AndroidNative.check_elf(binary, reader, AndroidNative.ABIS[abi][1])
        if 'libofe_encryption.so' not in deps or 'libc++_shared.so' not in deps or 'libcrypto.so' in deps:
            raise ValueError(f'Wrong shared dependencies for {abi}: {deps}')
        symbols = subprocess.check_output([exports, '-D', binary], text=True)
        if (' U Encryption_DecryptBuffer' not in symbols or 'EVP_' in symbols or
                symbols.count(' T Java_Extensions_CRunStringSplitter_') != 9):
            raise ValueError(f'JNI or Encryption ABI mismatch: {abi}')
        target = folder/'stripped'/LIB
        target.parent.mkdir(exist_ok=True)
        run([strip, '--strip-unneeded', '-o', target, binary])
        clients[abi] = target
    return clients


def check_shared(archive, installed):
    with zipfile.ZipFile(archive) as client:
        for name in ('Fini.zip', 'Encrypter.zip', 'OFEEncryption.zip'):
            if not (installed/name).is_file():
                continue
            with zipfile.ZipFile(installed/name) as other:
                for path in set(client.namelist()).intersection(other.namelist()):
                    if path.startswith('app/') and prebuilt.content(path,client.read(path)) != prebuilt.content(path,other.read(path)):
                        raise ValueError('Conflicting shared file with '+name+': '+path)


def verify(path):
    with zipfile.ZipFile(path) as archive:
        meta = 'StringSplitter-manifest.json'
        manifest = json.loads(archive.read(meta))
        hashes = manifest['sha256']
        if (manifest['abis'] != list(ABI) or manifest['api'] != API or manifest['runtime'] != 'OFEEncryption/1'
                or sorted(archive.namelist()) != sorted([meta, *hashes])):
            raise ValueError('Invalid Android manifest')
        expected = {f'app/src/main/jniLibs/{abi}/{lib}' for abi in ABI for lib in (*encryption.LIBRARIES, LIB)}
        expected.update('app/src/main/java/'+name for name in JAVA)
        expected.add(RULES)
        if {p for p in hashes if p.startswith('app/')} != expected or not set(encryption.NOTICES) <= hashes.keys():
            raise ValueError('Incomplete or unexpected Android Runtime inputs')
        for name, digest in hashes.items():
            data = archive.read(name)
            if not data or hashlib.sha256(data).hexdigest() != digest:
                raise ValueError('Corrupt Android file: '+name)
            if name.endswith('.so'):
                encryption.validate_elf_bytes(data, name.split('/')[-2], name)
            if name.endswith('.java') and data != (ANDROID/name).read_bytes():
                raise ValueError('Stale Java source: '+name)


def package(shared, output):
    source = FindTheWay.source_archive()
    clients = build(shared)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        stage = Path(tmp)
        def put(name, data):
            path = stage/name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        for path, data in shared.items():
            put(path, data)
        for abi, client in clients.items():
            put(f'app/src/main/jniLibs/{abi}/{LIB}', client.read_bytes())
        for path in JAVA:
            put('app/src/main/java/'+path, (MAIN/'java'/path).read_bytes())
        (stage/RULES).parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(stage/RULES, 'w') as rules:
            rules.writestr('META-INF/proguard/StringSplitter.pro',
                           '-keep class Extensions.CRunStringSplitter { *; }\n-keep interface _DeLib.StringListRef { *; }\n')
        put('licenses/Boost.txt', (EXT/'_3rdLib/Boost/LICENSE_1_0.txt').read_bytes())
        for file in (source, *(source.parent/name for name in ('COPYING', 'COPYING.LIB', 'aliases.h.build-version', 'README.md'))):
            put('source/iconv/'+file.name, file.read_bytes())
        hashes = {p.relative_to(stage).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                  for p in stage.rglob('*') if p.is_file()}
        put('StringSplitter-manifest.json', json.dumps(dict(abis=ABI, api=API, runtime='OFEEncryption/1',
                                                           sha256=hashes), indent=2).encode())
        PackageExtension.make_zip(stage, output)
        verify(output)
