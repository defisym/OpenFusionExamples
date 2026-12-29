"""Compile the actual decoded extension with the Apple SDK and owned Fusion declarations."""
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile

ios = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ios/'Tools'))
import make_ext


def run(*args):
    return subprocess.check_output(args, text=True).strip()


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    files = make_ext.read_extension(Path(sys.argv[1]).read_bytes())
    for name, data in files.items():
        path = root/name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    assert len(files['project.txt'].split(b'\0')) == 7
    assert b'CRunStringSplitter.mm' in files['project.txt']
    assert files['OFEStringSplitter/_DeLib/Split.cpp'] == (ios.parent/'_DeLib/Split.cpp').read_bytes()
    framework = root/'Frameworks/OFEEncryption.xcframework'
    libs = plistlib.loads((framework/'Info.plist').read_bytes())['AvailableLibraries']
    for entry in libs:
        simulator = entry.get('SupportedPlatformVariant') == 'simulator'
        sdk = 'iphonesimulator' if simulator else 'iphoneos'
        sysroot = run('xcrun','--sdk',sdk,'--show-sdk-path')
        binary = framework/entry['LibraryIdentifier']/entry['LibraryPath']/'OFEEncryption'
        for arch in entry['SupportedArchitectures']:
            target = arch+'-apple-ios17.0'+('-simulator' if simulator else '')
            obj = root/(target+'.o')
            run('xcrun','--sdk',sdk,'clang++','-std=c++20','-fno-objc-arc','-fexceptions','-fobjc-exceptions',
                '-target',target,'-isysroot',sysroot,'-I',root/'Classes/Extensions',
                '-I',root/'OFEStringSplitter/_DeLib','-I',root/'OFEStringSplitter/_3rdLib',
                '-I',root/'OFEStringSplitter/_3rdLib/Boost','-I',ios/'tests/runtime_fixture',
                '-include',Path(__file__).with_name('AdapterAPI.h'),'-c',root/'Classes/Extensions/CRunStringSplitter.mm','-o',obj)
            symbols = run('xcrun','nm','-u',obj)
            exports = run('xcrun','nm','-arch',arch,'-gU',binary)
            for name in ('_Encryption_DeriveKeyAndIv','_Encryption_DecryptBuffer'):
                assert name in symbols and name in exports
            assert '_EVP_' not in symbols and '_EVP_' not in exports
            print('Verified adapter and shared encryption imports',target)
