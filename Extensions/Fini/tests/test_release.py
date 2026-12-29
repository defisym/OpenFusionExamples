"""Cross-platform source ownership and Windows RunOnly release contract."""
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path
from unittest.mock import patch

repo = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(repo/'Extensions/_Script'))
import Fini as publisher
import FiniRelease as release


class ReleaseTest(unittest.TestCase):
    def test_shared_sources(self):
        sources=set(publisher.source_files())
        self.assertFalse([str(p) for p in sources if not p.is_file()])
        for name in ('IniCore.h','IniStorage.h','Main.cpp','Runtime.cpp'):
            self.assertIn(repo/'Extensions/Fini'/name,sources)

        for header in ('_DeLib/EventFiles.h', '_DeLib/FileAccess.h', '_DeLib/FileSystem.h', 'iOS/Files/FusionFiles.h'):
            self.assertIn(repo / 'Extensions' / header, sources)

    def test_owned_ios_source_inventory_excludes_local_sdk_project(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);private=root/'iOS/Fini/SDK/Private.xcodeproj/project.pbxproj';private.parent.mkdir(parents=True);private.write_text('private export fixture')
            with patch.object(publisher,'EXT',root):
                self.assertNotIn(private,publisher.source_files())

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


    def test_release_ignores_leftover_runtime_archives_and_installer(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            files, fusion = root/'Files', root/'Fusion'
            for name in (*release.WINDOWS, release.ANDROID, release.APPLE):
                (fusion/name).parent.mkdir(parents=True, exist_ok=True)
            for name in ('Examples/Fini/Fini.mfa', 'Help/Fini/Fini.md',
                         'Data/Runtime/Android/OFEEncryption.zip', 'Help/Fini/install_android_runtime.py'):
                (files/name).parent.mkdir(parents=True, exist_ok=True)
                (files/name).write_bytes(b'fixture')
            module = root/'windows.mfx'
            module.write_bytes(b'MZfixture')

            def android(_, stage, *, common, installed):
                self.assertEqual(common, root/'OFEEncryption.zip')
                self.assertEqual(installed, (fusion/release.ANDROID).parent)
                (stage/release.ANDROID).parent.mkdir(parents=True, exist_ok=True)
                (stage/release.ANDROID).write_bytes(b'android fixture')

            with patch.object(publisher, 'EXT', root), patch.object(release, 'FILES', files), \
                 patch.object(release.NativeArtifacts, 'resolve', return_value=root), \
                 patch.object(release, 'package_android', side_effect=android), \
                 patch.object(release.FiniIOS, 'export_payload', return_value={
                     'Classes/Extensions/CRunFini.h': b'header', 'Classes/Extensions/CRunFini.m': b'adapter'}):
                release.release(fusion, module, module)
            with zipfile.ZipFile(root/'Fini_Release.zip') as package:
                self.assertCountEqual(package.namelist(), [*release.WINDOWS, release.ANDROID,
                                      release.APPLE, 'Examples/Fini/Fini.mfa', 'Help/Fini/Fini.md'])
                for name in (*release.WINDOWS, release.ANDROID, release.APPLE):
                    self.assertEqual(package.read(name), (fusion/name).read_bytes())
            self.assertFalse((fusion/'Data/Runtime/Android/OFEEncryption.zip').exists())
            self.assertFalse((fusion/'Help/Fini/install_android_runtime.py').exists())
