"""Assemble and verify the complete Windows RunOnly distribution."""
import hashlib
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
import prebuilt

FILES = Fini.EXT / 'Fini/ToInstall/Files'
WINDOWS = ('Extensions/Unicode/Fini.mfx', 'Data/Runtime/Unicode/Fini.mfx')
ANDROID = 'Data/Runtime/Android/Fini.zip'
APPLE = 'Data/Runtime/iPhone/Fini.ext'


def check_android(client):
    with zipfile.ZipFile(client) as archive:
        name = 'Fini-manifest.json'
        manifest = json.loads(archive.read(name))
        if sorted(manifest['abis']) != sorted(Fini.ABIS):
            raise ValueError('Incomplete ABI set for Fini')
        if manifest['bundled'] != ['OFEEncryption/1'] or manifest['nativeAPI'] != 26:
            raise ValueError('Incorrect Fini runtime dependency')
        hashes = manifest['sha256']
        libraries = ('libfini.so', *Fini.encryption_runtime.LIBRARIES)
        expected = {f'app/src/main/jniLibs/{abi}/{lib}' for abi in Fini.ABIS for lib in libraries}
        expected.update('app/src/main/java/' + java for java in Fini.OWNED_JAVA)
        expected.add('app/libs/Fini-JNI-rules.jar')
        expected.update(Fini.header_licenses())
        expected.update(Fini.encryption_runtime.NOTICES)
        optional = 'licenses/NDK-TOOLCHAIN-NOTICE.txt'
        if set(hashes) - {optional} != expected or sorted(archive.namelist()) != sorted([name, *hashes]):
            raise ValueError('Missing or unexpected Fini.zip entries')
        for path, digest in hashes.items():
            data = archive.read(path)
            if not data or hashlib.sha256(data).hexdigest() != digest:
                raise ValueError('Invalid package hash: ' + path)
        for java in Fini.OWNED_JAVA:
            if archive.read('app/src/main/java/'+java) != (Fini.JAVA/java).read_bytes():
                raise ValueError('Stale Java adapter: ' + java)


def package_android(android, folder, *, common=None, installed=None):
    client = folder / ANDROID
    shared = prebuilt.distribution(common or android/'OFEEncryption.zip', installed,
                                   Fini.ABIS, 'Fini', folder.parent/'shared')
    Fini.package(client, {abi: android/abi for abi in Fini.ABIS}, include_sources=False,
                 runtime=shared)
    check_android(client)


def package_ios(apple, folder):
    payload = FiniIOS.export_payload(apple)
    codec = PackageExtension.extension_codec()
    runtime = folder / APPLE
    codec.write_extension('Fini', payload, runtime)
    payload['project.txt'] = codec.project_metadata('Fini', payload)
    if codec.read_extension(runtime.read_bytes()) != payload:
        raise ValueError('Fini.ext payload verification failed')
    return payload


def release(fusion, editor, runtime):
    cache = Path(os.environ.get('LOCALAPPDATA', Path.home()/'.cache'))/'OFE/native-artifacts'
    for name in (*WINDOWS, ANDROID, APPLE):
        if not (fusion/name).parent.is_dir():
            raise ValueError('Missing Fusion runtime: ' + str((fusion/name).parent))
    android = NativeArtifacts.resolve('fini-android', cache)
    common = NativeArtifacts.resolve('encryption-android', cache)/'OFEEncryption.zip'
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
        package_android(android, stage, common=common, installed=(fusion/ANDROID).parent)
        payload = package_ios(apple, stage)
        pending = Path(temp)/output.name
        PackageExtension.make_zip(stage, pending)
        with zipfile.ZipFile(pending) as archive:
            for name in (*WINDOWS, ANDROID, APPLE, 'Examples/Fini/Fini.mfa', 'Help/Fini/Fini.md'):
                if not archive.read(name) or archive.read(name) != (stage/name).read_bytes():
                    raise ValueError('Missing or stale release file: ' + name)
            if archive.testzip():
                raise ValueError('Corrupt Fini release ZIP')
            if PackageExtension.extension_codec().read_extension(archive.read(APPLE)) != payload:
                raise ValueError('Fini.ext payload verification failed')
        for name in (*WINDOWS, ANDROID, APPLE):
            data = (stage/name).read_bytes()
            for root in (FILES, fusion):
                apple_artifacts.atomic_write(root/name, data)
        help_file = 'Help/Fini/Fini.md'
        apple_artifacts.atomic_write(fusion/help_file, (stage/help_file).read_bytes())
        pending.replace(output)
    print('Verified Fini release:', output)
