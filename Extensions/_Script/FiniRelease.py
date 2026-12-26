"""Assemble and verify the complete Windows RunOnly distribution."""
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import tempfile
import zipfile

import Fini
import FiniIOS
import NativeArtifacts
import PackageExtension
import apple_artifacts

FILES = Fini.EXT / 'Fini/ToInstall/Files'
WINDOWS = ('Extensions/Unicode/Fini.mfx', 'Data/Runtime/Unicode/Fini.mfx')
ANDROID = 'Data/Runtime/Android/Fini.zip'
COMMON = 'Data/Runtime/Android/OFEEncryption.zip'
APPLE = 'Data/Runtime/iPhone/Fini.ext'


def check_android(data, owner):
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        name = owner + '-manifest.json'
        manifest = json.loads(archive.read(name))
        if sorted(manifest['abis']) != sorted(Fini.ABIS):
            raise ValueError('Incomplete ABI set for ' + owner)
        hashes = manifest['sha256']
        if sorted(archive.namelist()) != sorted([name, *hashes]):
            raise ValueError('Unexpected entries in ' + owner)
        for path, digest in hashes.items():
            if hashlib.sha256(archive.read(path)).hexdigest() != digest:
                raise ValueError('Invalid package hash: ' + path)
        if owner == 'Fini':
            libraries = ['libfini.so']
            if manifest['requires'] != ['OFEEncryption/1'] or manifest['nativeAPI'] != 26:
                raise ValueError('Incorrect Fini runtime dependency')
            for java in Fini.OWNED_JAVA:
                if archive.read('app/src/main/java/'+java) != (Fini.JAVA/java).read_bytes():
                    raise ValueError('Stale Java adapter: ' + java)
        else:
            libraries = ['libofe_encryption.so', 'libc++_shared.so']
            if manifest['abiVersion'] != 1 or manifest['runtime'] != owner or not archive.read('licenses/OpenSSL.txt'):
                raise ValueError('Invalid shared runtime')
        expected = {f'app/src/main/jniLibs/{abi}/{lib}' for abi in Fini.ABIS for lib in libraries}
        if {path for path in hashes if path.endswith('.so')} != expected:
            raise ValueError('Wrong packaged libraries: ' + owner)


def mobile(android, apple, folder):
    payload = FiniIOS.export_payload(apple)
    runtime = folder / APPLE
    PackageExtension.extension_codec().write_extension('Fini', payload, runtime)
    client = folder / ANDROID
    header = (Fini.EXT/'_3rdLib/simpleini/SimpleIni.h').read_bytes()
    start = header.index(b'Copyright (c)', header.index(b'@section licence'))
    licenses = {
        'licenses/SimpleIni.txt': header[start:header.index(b'*/', start)],
        'licenses/nlohmann-json.txt': (Fini.EXT/'_3rdLib/nlohmann/LICENSE.MIT').read_bytes(),
    }
    Fini.package(client, {abi: android/abi for abi in Fini.ABIS}, include_sources=False, licenses=licenses)
    shared = folder / COMMON
    shutil.copyfile(android/shared.name, shared)
    check_android(client.read_bytes(), 'Fini')
    check_android(shared.read_bytes(), 'OFEEncryption')
    payload["project.txt"] = PackageExtension.extension_codec().project_metadata("Fini", payload)
    return payload


def release(fusion, editor, runtime):
    cache = Path(os.environ.get('LOCALAPPDATA', Path.home()/'.cache'))/'OFE/native-artifacts'
    for name in (*WINDOWS, ANDROID, APPLE):
        if not (fusion/name).parent.is_dir():
            raise ValueError('Missing Fusion runtime: ' + str((fusion/name).parent))
    android = NativeArtifacts.resolve('fini-android', cache)
    apple = NativeArtifacts.resolve('encryption-ios', cache)
    output = Fini.EXT/'Fini_Release.zip'
    with tempfile.TemporaryDirectory(dir=output.parent, prefix='fini-release-') as temp:
        stage = Path(temp)/'Files'
        for name, source in zip(WINDOWS, (editor, runtime)):
            if source.read_bytes()[:2] != b'MZ':
                raise ValueError('Invalid Windows module: ' + name)
            (stage/name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, stage/name)
        for group, types in [('Examples', ('.mfa', '.ini')), ('Help', ('.md', '.png'))]:
            for path in (FILES/group/'Fini').iterdir():
                if path.suffix.lower() in types and path.is_file():
                    target = stage/path.relative_to(FILES)
                    target.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(path, target)
        installer = stage/'Help/Fini/install_android_runtime.py'
        shutil.copyfile(Fini.EXT/'Android_Gradle/cmake/Encryption/android_runtime.py', installer)
        payload = mobile(android, apple, stage)
        installed = fusion/COMMON
        if installed.exists() and installed.read_bytes() != (stage/COMMON).read_bytes():
            with zipfile.ZipFile(installed) as old, zipfile.ZipFile(stage/COMMON) as new:
                for name in new.namelist():
                    if name.endswith('.so') and old.read(name) != new.read(name):
                        raise ValueError('Conflicting installed OFEEncryption runtime: ' + name)
        pending = Path(temp)/output.name
        PackageExtension.make_zip(stage, pending)
        with zipfile.ZipFile(pending) as archive:
            for name in (*WINDOWS, ANDROID, COMMON, APPLE, 'Examples/Fini/Fini.mfa', 'Help/Fini/Fini.md'):
                if not archive.read(name) or archive.read(name) != (stage/name).read_bytes():
                    raise ValueError('Missing or stale release file: ' + name)
            if archive.testzip():
                raise ValueError('Corrupt Fini release ZIP')
            if PackageExtension.extension_codec().read_extension(archive.read(APPLE)) != payload:
                raise ValueError('Fini.ext payload verification failed')
        for name in (*WINDOWS, ANDROID, COMMON, APPLE):
            data = (stage/name).read_bytes()
            for root in (FILES, fusion):
                apple_artifacts.atomic_write(root/name, data)
        for name in ('Help/Fini/install_android_runtime.py', 'Help/Fini/Fini.md'):
            apple_artifacts.atomic_write(fusion/name, (stage/name).read_bytes())
        pending.replace(output)
    print('Verified Fini release:', output)
