"""Reuse only the verified, common subset of a cached or installed runtime."""
import hashlib
import json
from pathlib import Path
import zipfile

import android_runtime

EXT = android_runtime.EXT
PIN = Path(__file__).with_name('runtime.json')
SOURCES = ('_DeLib/Encryption/CAPI.cpp', '_DeLib/Encryption/CAPI.h', '_DeLib/Encryption/Core.h',
           '_DeLib/Encryption/KeyGen.h', '_DeLib/FileAccess.h', '_DeLib/UnicodeConversion.h',
           '_3rdLib/Encrypt-build/EncryptVersion.cmake', '_Script/Encryption/prepare_openssl.py',
           'Android_Gradle/app/src/main/cpp/Encryption/CMakeLists.txt',
           'Android_Gradle/cmake/Encryption/build_runtime.py',
           'Android_Gradle/cmake/Encryption/android_runtime.py', '_Script/FiniNativeTools.py')


def fingerprint(config):
    variant = {k: config[k] for k in ('native_api', 'ndk', 'cmake')}
    variant['abis'] = sorted(config['abis'])
    digest = hashlib.sha256(json.dumps(variant, sort_keys=True).encode())
    for name in SOURCES:
        digest.update(name.encode() + b'\0' + (EXT/name).read_bytes().replace(b'\r\n', b'\n'))
    return digest.hexdigest()


def content(name, data):
    # The same Java and license text may have passed through a Windows checkout.
    return data.replace(b'\r\n', b'\n') if name.endswith(('.java', '.txt')) else data


def find(config, cache, installed):
    pin = json.loads(PIN.read_bytes())
    if fingerprint(config) != pin['inputs']:
        return None
    # The ZIP timestamp and client-specific files can differ. Require byte-exact
    # native libraries and the reviewed redistribution notices.
    for path in (installed/'Fini.zip', installed/'OFEEncryption.zip',
                 *cache.glob('native-*/OFEEncryption.zip')):
        if not path.is_file():
            continue
        try:
            with zipfile.ZipFile(path) as archive:
                names = archive.namelist()
                if any(names.count(n) != 1 for n in pin['sha256']):
                    continue
                files = {name: archive.read(name) for name in pin['sha256']}
        except (OSError, zipfile.BadZipFile):
            continue
        if all(hashlib.sha256(content(n, files[n])).hexdigest() == h for n, h in pin['sha256'].items()):
            print('Verified OFEEncryption ABI 1 Android runtime:', path)
            return files
    return None


def select(archive, installed, abis, owner):
    """Use one verified set for every client, including the ZIP we redistribute."""
    current = android_runtime.runtime_files(archive, abis)
    if installed is None:
        return current
    pin = json.loads(PIN.read_bytes())['sha256']
    libraries = {k for k in current if k.endswith('.so')}
    selected = None
    for client in ('OFEEncryption', 'Fini', 'StringSplitter', 'Encrypter'):
        path = installed/(client+'.zip')
        if client == owner or not path.is_file():
            continue
        if client == 'OFEEncryption':
            files = android_runtime.runtime_files(path, abis)
        else:
            # A legacy, Java-only client doesn't participate in the native ABI.
            with zipfile.ZipFile(path) as package:
                names = package.namelist()
                if not any(n.endswith('/libofe_encryption.so') for n in names):
                    continue
                if any(names.count(n) != 1 for n in libraries):
                    raise ValueError('Incomplete shared libraries in '+str(path))
                files = {n: package.read(n) for n in libraries | set(pin) if n in names}
        if all(files[n] == current[n] for n in libraries):
            candidate = current
        elif (all(files[n] == current[n] for n in libraries if n.endswith('/libc++_shared.so'))
              and all(n in files and hashlib.sha256(content(n, files[n])).hexdigest() == h
                      for n, h in pin.items()) and libraries == {n for n in pin if n.endswith('.so')}):
            # Only the reviewed ABI 1 distribution can remain on an existing install.
            # This is not a cache hit and does not change the source fingerprint.
            candidate = {n: files[n] for n in pin}
        else:
            raise ValueError('Conflicting shared runtime or STL in '+str(path))
        if selected is not None and any(selected[n] != candidate[n] for n in libraries):
            raise ValueError('Conflicting installed encryption runtimes: '+str(path))
        selected = candidate
    return selected or current


def distribution(archive, installed, abis, owner, work):
    files = select(archive, installed, abis, owner)
    if installed and (installed/'OFEEncryption.zip').is_file():
        return installed/'OFEEncryption.zip'
    with zipfile.ZipFile(archive) as package:
        if all(n in package.namelist() and package.read(n) == data for n, data in files.items()):
            return archive
    # Only an embedded, pinned client was installed. Extract the common subset
    # into a private staging area without modifying the original or the cache.
    work.mkdir(parents=True, exist_ok=True)
    output = work/'OFEEncryption.zip'
    manifest = dict(runtime='OFEEncryption', abiVersion=1, abis=list(abis),
                    sha256={n: hashlib.sha256(data).hexdigest() for n, data in files.items()})
    with zipfile.ZipFile(output, 'w', zipfile.ZIP_DEFLATED) as package:
        for name, data in files.items():
            package.writestr(name, data)
        package.writestr('OFEEncryption-manifest.json', json.dumps(manifest))
    android_runtime.runtime_files(output, abis)
    return output
