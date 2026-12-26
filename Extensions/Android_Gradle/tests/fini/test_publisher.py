"""Synthetic ELF fixtures test validation/ownership, never serve as release binaries."""
import importlib.util,struct,tempfile,unittest,zipfile,io
import json
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from unittest.mock import patch
repo=Path(__file__).resolve().parents[4]
spec=importlib.util.spec_from_file_location('fini_publish',repo/'Extensions/_Script/Fini.py');publisher=importlib.util.module_from_spec(spec);spec.loader.exec_module(publisher)
def elf(machine=183,align=16384):
    data=bytearray(120);data[:6]=b'\x7fELF\x02\x01';struct.pack_into('<H',data,18,machine);struct.pack_into('<Q',data,32,64);struct.pack_into('<HH',data,54,56,1);struct.pack_into('<I',data,64,1);struct.pack_into('<Q',data,112,align);return data
class PublisherTest(unittest.TestCase):
    def test_package_ownership_and_additive_rules(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            for name in ('libfini.so','libc++_shared.so'):(root/name).write_bytes(elf())
            output=root/'Fini.zip';publisher.package(output,{'arm64-v8a':root},False)
            with zipfile.ZipFile(output) as z:
                names=z.namelist();self.assertIn('app/src/main/java/Extensions/CRunFini.java',names)
                self.assertIn('app/src/main/jniLibs/arm64-v8a/libfini.so',names)
                self.assertFalse(any(n.endswith('build.gradle') or '/Runtime/' in n or '/Objects/' in n for n in names))
                with zipfile.ZipFile(io.BytesIO(z.read('app/libs/Fini-JNI-rules.jar'))) as rules:self.assertIn('META-INF/proguard/Fini.pro',rules.namelist())
    def test_shared_sources(self):
        sources=set(publisher.source_files())
        self.assertFalse([str(p) for p in sources if not p.is_file()])
        for name in ('IniCore.h','IniStorage.h','Main.cpp','Runtime.cpp'):
            self.assertIn(repo/'Extensions/Fini'/name,sources)

        for header in ('_DeLib/EventFiles.h', '_DeLib/FileAccess.h', 'iOS/Files/FusionFiles.h'):
            self.assertIn(repo / 'Extensions' / header, sources)

    def test_owned_ios_source_inventory_excludes_local_sdk_project(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);private=root/'iOS/Fini/SDK/Private.xcodeproj/project.pbxproj';private.parent.mkdir(parents=True);private.write_text('private export fixture')
            with patch.object(publisher,'EXT',root):
                self.assertNotIn(private,publisher.source_files())

    def test_invalid_architecture_alignment_and_atomic_failure(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);binary=root/'libfini.so';output=root/'Fini.zip';output.write_bytes(b'old output')
            for data in (b'invalid',elf(machine=62),elf(align=4096)):
                binary.write_bytes(data)
                with self.assertRaises(RuntimeError):publisher.package(output,{'arm64-v8a':root},False)
                self.assertEqual(output.read_bytes(),b'old output')
    def test_run_only_stages_windows_before_mobile_publishing(self):
        project = ET.parse(repo / 'Extensions/Fini/Fini.vcxproj')
        target = project.find(".//{*}Target[@Name='StageFini']")
        self.assertEqual(target.get('AfterTargets'), 'Build')
        self.assertIn('DesignTimeBuild', target.get('Condition'))
        self.assertNotIn('Debug Unicode', target.get('Condition'))

        steps = [node.tag.split('}')[-1] for node in target]
        self.assertEqual(steps, ['PropertyGroup', 'MSBuild', 'Copy', 'Copy', 'Exec'])
        self.assertIn('Configuration=Release Unicode', target.find('{*}MSBuild').get('Properties'))
        self.assertIn('--run-only', target.find('{*}Exec').get('Command'))
        self.assertIn('ToInstall', target.find('{*}Copy').get('DestinationFolder'))
        publish = target.find('{*}Exec')
        self.assertEqual(publish.get('Condition'), "'$(Configuration)'=='Run_Only Unicode'")
        self.assertIn('Fini.bat', publish.get('Command'))
        self.assertIn('FusionRoot=', publish.get('EnvironmentVariables'))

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
            with patch.object(publisher, 'EXT', root), patch.object(publisher, 'source_files', return_value=[]):
                with self.assertRaisesRegex(RuntimeError, 'Conflicting'):
                    publisher.publish_android(stages, stages, {}, None, project)

            for path in (plugin, shared, release):
                self.assertEqual(path.read_bytes(), b'previous')
            self.assertFalse(installed.with_name('libofe_encryption.so').exists())

    def test_development_subset_preserves_complete_release(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            runtime = root / 'Fini/ToInstall/Files/Data/Runtime'
            (runtime / 'iPhone').mkdir(parents=True)
            stale = runtime / 'iPhone/Fini.ext'
            stale.write_bytes(b'old')
            release = root/'Fini_Release.zip'
            release.write_bytes(b'complete')
            publisher.stage_development({runtime / 'Android/Fini.zip': b'new'})
            self.assertEqual(release.read_bytes(), b'complete')
            self.assertEqual((runtime/'Android/Fini.zip').read_bytes(), b'new')
            self.assertEqual(stale.read_bytes(), b'old')

    def test_run_only_rejects_development_subset(self):
        with patch.object(sys, 'argv', ['Fini.py', '--run-only', '--abis', 'x86']):
            with self.assertRaisesRegex(ValueError, 'all release ABIs'):
                publisher.main()

if __name__=='__main__':unittest.main()
