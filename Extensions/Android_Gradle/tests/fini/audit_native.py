#!/usr/bin/env python3
"""Audit only the Fini.zip that Fusion extracts into an Android project."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

repo = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(repo/'Extensions/_Script'))
import AndroidNative
import FiniRelease


def symbols(llvm, library):
    return subprocess.check_output([llvm/'llvm-nm', '-D', '--defined-only', library], text=True)


def audit(package, llvm):
    FiniRelease.check_android(package)
    system = {'libc.so', 'libdl.so', 'libm.so', 'libz.so', 'liblog.so', 'libandroid.so'}
    with tempfile.TemporaryDirectory() as temp, zipfile.ZipFile(package) as plugin:
        for abi, (_, machine) in AndroidNative.ABIS.items():
            prefix = f'app/src/main/jniLibs/{abi}/'
            libs = {}
            for name in plugin.namelist():
                if name.startswith(prefix) and name.endswith('.so'):
                    libs[Path(name).name] = Path(plugin.extract(name, temp))
            for name, library in libs.items():
                needed = set(AndroidNative.check_elf(library, llvm/'llvm-readelf', machine))
                missing = needed - system - libs.keys()
                if missing:
                    raise ValueError(f'{abi}/{name} missing dependencies: {sorted(missing)}')
                if name == 'libfini.so' and 'libofe_encryption.so' not in needed:
                    raise ValueError('Missing shared encryption import: ' + abi)
            client = symbols(llvm, libs['libfini.so'])
            if 'EVP_' in client or 'Encryption_EncryptBuffer' in client:
                raise ValueError('Embedded crypto implementation: ' + abi)
            exported = symbols(llvm, libs['libofe_encryption.so'])
            if ('Encryption_EncryptBuffer' not in exported or 'Encryption_DeriveKeyAndIv' not in exported
                    or 'EVP_' in exported):
                raise ValueError('Incorrect encryption exports: ' + abi)
    print('PASS: standalone Fini.zip, four ABIs, ELF alignment, dependencies and C ABI')


if __name__ == '__main__':
    ndk = os.getenv('ANDROID_NDK_HOME')
    if not ndk:
        ndk = json.loads((repo/'work/fini-android/toolchain.json').read_text())['ndk']
    llvm = next((Path(ndk)/'toolchains/llvm/prebuilt').iterdir())/'bin'
    stage = Path(os.getenv('FINI_MOBILE', FiniRelease.FILES))
    audit(stage/FiniRelease.ANDROID, llvm)
