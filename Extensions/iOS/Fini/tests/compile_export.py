"""Compile the actual decoded .ext on Apple SDKs with the owned Runtime fixture."""
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile

ios = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ios/'Tools'))
import make_ext


def run(*args):
    return subprocess.check_output(args, text=True).strip()


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for name, data in make_ext.read_extension(Path(sys.argv[1]).read_bytes()).items():
        path = root/name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    for name in ('CRMvt.h', 'CRCom.h'):
        (root/name).write_text('#import "AdapterAPI.h"\n')
    runtime = root/'Classes/Extensions'
    framework = root/'Frameworks/OFEEncryption.xcframework'
    info = plistlib.loads((framework/'Info.plist').read_bytes())
    for entry in info['AvailableLibraries']:
        simulator = entry.get('SupportedPlatformVariant') == 'simulator'
        sdk = 'iphonesimulator' if simulator else 'iphoneos'
        sysroot = run('xcrun', '--sdk', sdk, '--show-sdk-path')
        binary = framework/entry['LibraryIdentifier']/entry['LibraryPath']/'OFEEncryption'
        for arch in entry['SupportedArchitectures']:
            target = arch+'-apple-ios17.0'+('-simulator' if simulator else '')
            obj = root/(target+'.o')
            run('xcrun', '--sdk', sdk, 'clang++', '-std=c++20', '-fno-objc-arc',
                '-fexceptions', '-fobjc-exceptions', '-target', target, '-isysroot', sysroot,
                '-I', root, '-I', runtime, '-I', root/'OFEFini/_DeLib',
                '-I', ios/'tests/runtime_fixture', '-I', Path(__file__).parent,
                '-include', 'AdapterAPI.h', '-c', runtime/'CRunFini.mm', '-o', obj)
            symbols = run('xcrun', 'nm', '-u', obj)
            exports = run('xcrun', 'nm', '-arch', arch, '-gU', binary)
            required = {line.split()[-1] for line in symbols.splitlines() if '_Encryption_' in line}
            provided = {line.split()[-1] for line in exports.splitlines() if line.split()}
            if not required or required - provided or '_EVP_' in exports:
                raise ValueError(f'Unexpected shared ABI for {target}: {required - provided}')
            print('Compiled adapter and verified shared symbols:', target)
