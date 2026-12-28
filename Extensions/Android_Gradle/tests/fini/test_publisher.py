"""Exercise the Android ZIP that Fusion selects for Fini."""
import io
import hashlib
import json
import struct
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

repo = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(repo/'Extensions/_Script'))
import Fini as publisher
import FiniRelease


def elf(machine=183,align=16384):
    data=bytearray(120);data[:6]=b'\x7fELF\x02\x01';struct.pack_into('<H',data,18,machine);struct.pack_into('<Q',data,32,64);struct.pack_into('<HH',data,54,56,1);struct.pack_into('<I',data,64,1);struct.pack_into('<Q',data,112,align);return data


class PublisherTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.stages = {'arm64-v8a': self.root}
        self.notices = {'licenses/OpenSSL.txt': b'OpenSSL', 'licenses/NDK-NOTICE.txt': b'NDK'}
        self.output = self.root/'Fini.zip'
        for lib in ('libfini.so', 'libofe_encryption.so', 'libc++_shared.so'):
            (self.root/lib).write_bytes(elf())
        self.runtime = publisher.encryption_runtime.publish(
            self.stages, self.notices, self.root/'runtime.zip', include_sources=False)

    def test_embedded_runtime_and_separate_distribution_must_agree(self):
        shared = FiniRelease.prebuilt
        runtime = publisher.encryption_runtime
        source = runtime.runtime_files(self.runtime)
        pin = self.root/'runtime.json'
        pin.write_text(json.dumps({'sha256': {k: hashlib.sha256(v).hexdigest() for k,v in source.items()}}))
        publisher.package(self.output, self.stages, include_sources=False, runtime=self.runtime)
        (self.root/'libofe_encryption.so').write_bytes(elf()+b'new')
        current = runtime.publish(self.stages, self.notices, self.root/'new.zip', include_sources=False)
        distributed = self.root/'OFEEncryption.zip'
        with patch.object(shared, 'PIN', pin):
            chosen = shared.distribution(current, self.root, self.stages, 'NeoStr', self.root/'stage')
            self.assertEqual(runtime.runtime_files(chosen), source)
            distributed.write_bytes(current.read_bytes())
            with self.assertRaisesRegex(ValueError, 'Conflicting'):
                shared.select(current, self.root, self.stages, 'NeoPic')
            self.assertEqual(distributed.read_bytes(), current.read_bytes())
            distributed.write_bytes(self.runtime.read_bytes())
            self.assertEqual(shared.distribution(current, self.root, self.stages, 'NeoPic',
                                                 self.root/'stage'), distributed)
            (self.root/'libc++_shared.so').write_bytes(elf()+b'other STL')
            runtime.publish(self.stages, self.notices, current, include_sources=False)
            with self.assertRaisesRegex(ValueError, 'Conflicting'):
                shared.select(current, self.root, self.stages, 'StringSplitter')

    def test_self_contained_development_package(self):
        with patch.object(publisher, 'EXT', self.root), patch.object(
                publisher, 'header_licenses', return_value={'licenses/SimpleIni.txt': b'license'}):
            publisher.publish_android(self.stages, self.stages, self.notices, self.root, None)
        folder = self.root/'Data/Runtime/Android'
        self.assertEqual(list(folder.iterdir()), [folder/'Fini.zip'])
        with zipfile.ZipFile(folder/'Fini.zip') as z:
            names = z.namelist()
            self.assertIn('app/src/main/java/Extensions/CRunFini.java', names)
            self.assertFalse(any(n.endswith(('build.gradle', '.zip')) or '/Runtime/' in n
                                 or '/Objects/' in n or n.startswith('source/') for n in names))
            for name in ('libfini.so', 'libofe_encryption.so', 'libc++_shared.so'):
                self.assertEqual(z.read('app/src/main/jniLibs/arm64-v8a/'+name), elf())
            for name, data in self.notices.items():
                self.assertEqual(z.read(name), data)
            self.assertEqual(json.loads(z.read('Fini-manifest.json'))['bundled'], ['OFEEncryption/1'])
            with zipfile.ZipFile(io.BytesIO(z.read('app/libs/Fini-JNI-rules.jar'))) as rules:
                self.assertIn('META-INF/proguard/Fini.pro', rules.namelist())
        with self.assertRaisesRegex(ValueError, 'Incomplete ABI'):
            FiniRelease.check_android(folder/'Fini.zip')

    def test_bad_shared_inputs_preserve_previous_output(self):
        self.output.write_bytes(b'previous')
        with zipfile.ZipFile(self.runtime) as z:
            original = {name: z.read(name) for name in z.namelist()}
        for case in ('abi', 'version', 'hash', 'missing_stl', 'unexpected', 'notice'):
            with self.subTest(case=case):
                files = original.copy()
                metadata = 'OFEEncryption-manifest.json'
                manifest = json.loads(files[metadata])
                stl = 'app/src/main/jniLibs/arm64-v8a/libc++_shared.so'
                if case == 'abi':
                    manifest['abis'] = ['x86']
                elif case == 'version':
                    manifest['abiVersion'] = 2
                elif case == 'hash':
                    files[stl] += b'corrupt'
                elif case == 'missing_stl':
                    del files[stl]
                elif case == 'unexpected':
                    files['app/build.gradle'] = b'bad'
                elif case == 'notice':
                    del files['licenses/OpenSSL.txt']
                    del manifest['sha256']['licenses/OpenSSL.txt']
                files[metadata] = json.dumps(manifest).encode()
                with zipfile.ZipFile(self.runtime, 'w') as z:
                    for name, data in files.items():
                        z.writestr(name, data)
                with self.assertRaises(RuntimeError):
                    publisher.package(self.output, self.stages, False, runtime=self.runtime)
                self.assertEqual(self.output.read_bytes(), b'previous')

    def test_manual_staging_is_idempotent(self):
        (self.root/'app').mkdir()
        for _ in range(2):
            publisher.encryption_runtime.install_once(self.runtime, self.root)
        self.assertCountEqual([p.name for p in (self.root/'app').rglob('*.so')],
                              ['libofe_encryption.so', 'libc++_shared.so'])

    def test_invalid_architecture_alignment_and_atomic_failure(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);binary=root/'libfini.so';output=root/'Fini.zip';output.write_bytes(b'old output')
            for data in (b'invalid',elf(machine=62),elf(align=4096)):
                binary.write_bytes(data)
                with self.assertRaises(RuntimeError):publisher.package(output,{'arm64-v8a':root},False)
                self.assertEqual(output.read_bytes(),b'old output')

    def test_prepare_only_does_not_publish(self):
        with tempfile.TemporaryDirectory() as temp:
            args = ['Fini.py', '--prepare-only', '--build', temp]
            tools = {key: key for key in ('sdk', 'ndk', 'cmake', 'ninja')}
            with patch.object(sys, 'argv', args), patch.object(publisher, 'prepare_apple') as apple:
                with patch.object(publisher.FiniNativeTools, 'prepare', return_value=tools):
                    publisher.main()
                apple.assert_not_called()

    def test_incomplete_shared_archive_does_not_install(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / 'app').mkdir()
            archive = root / 'common.zip'
            manifest = dict(runtime='OFEEncryption', abiVersion=1, abis=['arm64-v8a'], sha256={})
            with zipfile.ZipFile(archive, 'w') as zipped:
                zipped.writestr('OFEEncryption-manifest.json', json.dumps(manifest))

            with self.assertRaisesRegex(RuntimeError, 'Incomplete'):
                publisher.encryption_runtime.install_once(archive, root)
            self.assertFalse((root / 'app/src').exists())

    def test_conflicting_runtime_preserves_published_packages(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            plugin = root / 'Fini/ToInstall/Files/Data/Runtime/Android/Fini.zip'
            shared = root / 'Android_Gradle/cmake/Encryption/ToInstall/OFEEncryption.zip'
            release = root / 'Fini_Release.zip'
            for path in (plugin, shared, release):
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b'previous')

            project = root / 'export'
            installed = project / 'app/src/main/jniLibs/arm64-v8a/libc++_shared.so'
            installed.parent.mkdir(parents=True)
            installed.write_bytes(b'conflict')
            for name in ('libfini.so', 'libofe_encryption.so', 'libc++_shared.so'):
                (root / name).write_bytes(elf())

            stages = {'arm64-v8a': root}
            with patch.object(publisher, 'EXT', root), patch.object(publisher, 'header_licenses', return_value={}):
                with self.assertRaisesRegex(RuntimeError, 'Conflicting'):
                    publisher.publish_android(stages, stages, self.notices, None, project)

            for path in (plugin, shared, release):
                self.assertEqual(path.read_bytes(), b'previous')
            self.assertFalse(installed.with_name('libofe_encryption.so').exists())
