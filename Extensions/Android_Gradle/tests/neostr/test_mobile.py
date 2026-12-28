"""SDK-independent event coverage and packaging checks with synthetic Apple archives."""
import copy
import graphlib
import hashlib
import json
from pathlib import Path
import plistlib
import re
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile

EXT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(EXT/'_Script'))
import NeoStr
from xcode_project import render


def cases(source, start, stop):
    part = source.split(start, 1)[1].split(stop, 1)[0]
    return set(map(int, re.findall(r'case\s+(\d+):', part)))


def fixture(root):
    for sdk in ('iphoneos', 'iphonesimulator'):
        (root/f'libNeoStr_{sdk}.a').write_bytes(b'!<arch>\nfixture')
    (root/'HarfBuzz-COPYING.txt').write_bytes(b'fixture')
    (root/'OpenSSL-LICENSE.txt').write_bytes(b'fixture')
    folder = root/'OFEEncryption.xcframework'
    variants = []
    for name in ('device', 'simulator'):
        lib = folder/name/'OFEEncryption.framework'
        (lib/'Headers').mkdir(parents=True)
        (lib/'Headers/CAPI.h').write_bytes((EXT/'_DeLib/Encryption/CAPI.h').read_bytes())
        (lib/'OFEEncryption').write_bytes(b'fixture')
        entry = dict(LibraryIdentifier=name, LibraryPath=lib.name, SupportedPlatform='ios',
                     SupportedArchitectures=['arm64'])
        if name == 'simulator':
            entry.update(SupportedPlatformVariant=name, SupportedArchitectures=['arm64', 'x86_64'])
        variants.append(entry)
    (folder/'Info.plist').write_bytes(plistlib.dumps({'AvailableLibraries': variants}))


class Mobile(unittest.TestCase):
    def test_windows_event_numbers(self):
        win = (EXT/'NeoStr/Main.h').read_text(encoding='utf-8-sig')
        core = (EXT/'_DeLib/NeoStrRuntime.cpp').read_text()
        android = (EXT/'Android_Gradle/app/src/main/java/Extensions/CRunNeoStr.java').read_text()
        ios = (EXT/'iOS/NeoStr/Runtime/NeoStrAdapter.mm').read_text()
        def expected(name):
            n = int(re.search(r'#define\s+'+name+r'_LAST\s+(\d+)', win)[1])
            return set(range(n))
        self.assertEqual(expected('CND'), {0, 1, 2, 3})
        self.assertEqual(cases(android, 'boolean condition(', 'public void action('), expected('CND'))
        self.assertEqual(cases(android, 'public void action(', 'public CValue expression('), expected('ACT'))
        self.assertEqual(cases(ios, 'void)action:', 'CValue*)expression:'), expected('ACT'))
        self.assertEqual(cases(core, 'void action(', 'bool condition('), expected('ACT'))
        self.assertEqual(cases(core, 'double expression(', 'struct NeoStrApp'), expected('EXP'))
        self.assertEqual(cases(android, 'public CValue expression(', 'getRunObjectFont('),
                         cases(ios, 'CValue*)expression:', 'getRunObjectFont'))
        for adapter in (android, ios):
            self.assertIn('getNumberOfConditions', adapter)
            self.assertIn('return 4;', adapter)
            self.assertIn('renderScaledRotatedImage', adapter)
            self.assertIn('getImageFromHandle', adapter)
            self.assertIn('getObjectFromFixed', adapter)
            self.assertIn('[228]', adapter)

    def test_dependencies(self):
        config = copy.deepcopy(NeoStr.CONFIG)
        order = NeoStr.dependencies(config, ['android', 'ios', 'android'])
        self.assertEqual(len(order), 4)
        for p in ('android', 'ios'):
            self.assertLess(order.index(config[p]['common']), order.index(config[p]['component']))
        config['dependencies']['encryption-android'].append('neostr-android')
        with self.assertRaises(graphlib.CycleError):
            NeoStr.dependencies(config, ['android'])
        config['dependencies']['neostr-ios'] = ['missing']
        with self.assertRaisesRegex(ValueError, 'missing'):
            NeoStr.dependencies(config, ['ios'])

    def test_shared_runtime_conflicts_leave_the_export_untouched(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            runtime = root/'Data/Runtime/Android'
            runtime.mkdir(parents=True)
            prefix = 'app/src/main/jniLibs/arm64-v8a/'
            lib = prefix+'libofe_encryption.so'
            stl = prefix+'libc++_shared.so'
            target = root/stl
            target.parent.mkdir(parents=True)
            target.write_bytes(b'already installed')
            # Use one arm64 PT_LOAD and the redistribution notices required by all clients.
            elf = bytearray(120)
            elf[:6] = b'\x7fELF\x02\x01'
            struct.pack_into('<H', elf, 18, 183)
            struct.pack_into('<Q', elf, 32, 64)
            struct.pack_into('<HH', elf, 54, 56, 1)
            struct.pack_into('<I', elf, 64, 1)
            struct.pack_into('<Q', elf, 112, 16384)
            files = {lib: bytes(elf)+b'common', stl: bytes(elf)+b'different',
                     'licenses/OpenSSL.txt': b'OpenSSL', 'licenses/NDK-NOTICE.txt': b'NDK'}
            hashes = {name: hashlib.sha256(blob).hexdigest() for name, blob in files.items()}
            manifest = dict(runtime='OFEEncryption', abiVersion=1, abis=['arm64-v8a'], sha256=hashes)
            with zipfile.ZipFile(runtime/'OFEEncryption.zip','w') as archive:
                for name, blob in files.items():
                    archive.writestr(name, blob)
                archive.writestr('OFEEncryption-manifest.json',json.dumps(manifest))
            with zipfile.ZipFile(runtime/'NeoStr.zip','w') as archive:
                archive.writestr('NeoStr-manifest.json',json.dumps(dict(sha256={})))
            with self.assertRaisesRegex(RuntimeError, 'Conflicting'):
                NeoStr.neostr_android.install_common(runtime, root)
            self.assertFalse((root/lib).exists())
            self.assertEqual(target.read_bytes(), b'already installed')
            target.write_bytes(files[stl])
            for attempt in range(2):
                NeoStr.neostr_android.install_common(runtime, root)
                self.assertEqual((root/lib).read_bytes(), files[lib])

    def test_export_and_shared_framework(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            fixture(root)
            export = root/'export'
            client, shared = NeoStr.neostr_ios.package(root/'dist', root, root)
            codec = NeoStr.PackageExtension.extension_codec()
            payload = codec.read_extension(client.read_bytes())
            self.assertEqual(payload['project.txt'].count(b'\0'), 6)
            self.assertIn(b'NeoStrAdapter.mm in Sources', payload['project.txt'])
            self.assertFalse(any('OFEEncryption' in path for path in payload))
            for name, data in payload.items():
                path = export/name
                path.parent.mkdir(exist_ok=True, parents=True)
                path.write_bytes(data)
            with zipfile.ZipFile(shared) as archive:
                archive.extractall(export/'Frameworks')
            bundle = export/'Host.xcodeproj'
            bundle.mkdir()
            project = bundle/'project.pbxproj'
            settings = dict(OTHER_LDFLAGS=['-keep'], IPHONEOS_DEPLOYMENT_TARGET='18.0',
                            DEVELOPMENT_TEAM='retain', CLANG_CXX_LANGUAGE_STANDARD='c++20')
            objects = dict(root=dict(isa='PBXProject', mainGroup='group', buildConfigurationList='list'),
                           group=dict(isa='PBXGroup', children=[]),
                           target=dict(isa='PBXNativeTarget', name='Host', buildPhases=['links'],
                                       productType='com.apple.product-type.application', buildConfigurationList='list'),
                           links=dict(isa='PBXFrameworksBuildPhase', files=[]),
                           list=dict(isa='XCConfigurationList', buildConfigurations=['debug']),
                           debug=dict(isa='XCBuildConfiguration', buildSettings=settings))
            project.write_text(render(dict(objects=objects, rootObject='root')))
            args = [sys.executable, '-B', export/'configure_neostr_export.py', bundle]
            subprocess.run(args, check=True)
            first = project.read_text()
            subprocess.run(args, check=True)
            self.assertEqual(first, project.read_text())
            for marker in ('-lNeoStr_iphoneos', '-lNeoStr_iphonesimulator', '18.0', 'retain', 'c++20',
                           'CodeSignOnCopy', '-keep', 'arm64'):
                self.assertIn(marker, first)
            self.assertEqual(first.count('Frameworks/OFEEncryption.xcframework'), 1)
            previous = client.read_bytes()
            (root/'libNeoStr_iphoneos.a').write_bytes(b'bad')
            with self.assertRaisesRegex(ValueError, 'iphoneos'):
                NeoStr.neostr_ios.package(root/'dist', root, root)
            self.assertEqual(previous, client.read_bytes())


if __name__ == '__main__':
    unittest.main()
