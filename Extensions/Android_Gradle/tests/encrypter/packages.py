"""Audit Encrypter.zip alone and optionally alongside a bundled Fini.zip."""
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import warnings
import zipfile

EXT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(EXT/'_Script'))
import Encrypter as port

android = port.android


def audit(folder, fini=None):
    client = folder/'Encrypter.zip'
    config = port.CONFIG['android']
    fingerprint = android.prebuilt.fingerprint
    assert fingerprint(config) != fingerprint(dict(config, native_api=config['native_api']+1))
    normalized = android.prebuilt.content
    for name in ('file.java', 'licenses/NDK-NOTICE.txt'):
        assert normalized(name, b'a\r\nb\nc') == normalized(name, b'a\nb\nc')
        assert normalized(name, b'a\r\nb\nc') != normalized(name, b'a\nB\nc')
    assert normalized('lib.so', b'a\r\nb') != normalized('lib.so', b'a\nb')
    with zipfile.ZipFile(client) as z:
        manifest = json.loads(z.read('Encrypter-manifest.json'))
        assert manifest['extension'] == 'Encrypter' and manifest['artifactKind'] == 'runtime'
        assert manifest['bundled'] == ['OFEEncryption/1'] and 'requires' not in manifest
        assert sorted(manifest['abis']) == sorted(android.android_runtime.ABIS)
        assert manifest['nativeAPI'] == config['native_api']
        expected = {'app/src/main/java/'+n for n in android.JAVA}
        expected.update(f'app/src/main/jniLibs/{abi}/{lib}' for abi in manifest['abis']
                        for lib in ('libencrypter.so', 'libofe_encryption.so', 'libc++_shared.so'))
        expected.update(android.NOTICES)
        rules = 'app/libs/Encrypter-JNI-rules.jar'
        expected.add(rules)
        assert expected == set(manifest['sha256'])
        assert sorted(z.namelist()) == sorted([*expected, 'Encrypter-manifest.json'])
        for name, digest in manifest['sha256'].items():
            data = z.read(name)
            assert data and hashlib.sha256(data).hexdigest() == digest
            if name.endswith('.so'):
                android.android_runtime.validate_elf_bytes(data, name.split('/')[-2], name)
        with zipfile.ZipFile(io.BytesIO(z.read(rules))) as jar:
            assert b'Extensions.CRunEncrypter' in jar.read('META-INF/proguard/Encrypter.pro')
        shared = {n: z.read(n) for n in android.shared_libraries(config['abis']).union(android.NOTICES)}

    if fini:
        assert fini.is_file()
        android.check_compatibility(client, fini)
        with zipfile.ZipFile(fini) as other:
            common = expected.intersection(other.namelist())
            assert set(shared).issubset(common)
            print('Compatible shared files with Fini:', len(common))

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        other = root/'Fini.zip'
        android.check_compatibility(client, other)
        target = 'app/src/main/jniLibs/arm64-v8a/libofe_encryption.so'
        for fault in ('missing', 'modified', 'duplicate'):
            with zipfile.ZipFile(other, 'w') as z, warnings.catch_warnings():
                warnings.filterwarnings('ignore', message='Duplicate name:', category=UserWarning)
                z.writestr('Fini-manifest.json', json.dumps({'bundled': ['OFEEncryption/1']}))
                for name, data in shared.items():
                    if name == target:
                        if fault == 'missing':
                            continue
                        if fault == 'modified':
                            data += b'x'
                        if fault == 'duplicate':
                            z.writestr(name, data)
                    z.writestr(name, data)
            assert android.prebuilt.find(config, root, root) is None
            try:
                android.check_compatibility(client, other)
            except ValueError as error:
                assert target in str(error)
            else:
                raise AssertionError('Accepted ' + fault + ' shared library')
    print('Standalone Android ZIP and collision checks passed')


if __name__ == '__main__':
    audit(*(Path(arg) for arg in sys.argv[1:]))
