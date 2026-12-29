"""Check the packaged adapter with the owned Runtime fixture and real Apple SDKs."""
from pathlib import Path
import subprocess
import sys

PLUGIN = Path(__file__).resolve().parents[1]
EXT = PLUGIN.parents[1]
sys.path.insert(0, str(PLUGIN))
from publish import build, extension_codec

native, out = map(Path, sys.argv[1:])
package = out / 'Func.ext'
build(native, package)
for name, data in extension_codec().read_extension(package.read_bytes()).items():
    path = out / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
runtime = out / 'Classes/Extensions'
fixture = EXT / 'iOS/tests/runtime_fixture'
common = ['-std=c++11', '-fno-objc-arc', '-fobjc-exceptions', '-I', fixture, '-I', runtime,
          runtime / 'FuncRuntime.mm', fixture / 'RuntimeModel.mm', PLUGIN / 'tests/RuntimeTest.mm',
          '-framework', 'Foundation']
for sdk, target in [('iphoneos', 'arm64-apple-ios17.0'), ('iphonesimulator', 'arm64-apple-ios17.0-simulator')]:
    tools = ['xcrun', '--sdk', sdk]
    sdkroot = subprocess.check_output(tools + ['--show-sdk-path'], text=True).strip()
    flags = ['-target', target, '-isysroot', sdkroot]
    subprocess.run(tools + ['clang', *flags, '-fno-objc-arc', '-c', runtime/'CRunFunc.m',
                             '-o', out/'message.o'], check=True)
    subprocess.run(tools + ['clang++', *flags, *common, '-L', out, out/'message.o',
                             '-framework', 'UIKit', '-o', out/sdk], check=True)

subprocess.run(['clang++', '-std=c++20', '-I', EXT/'_DeLib', '-c', EXT/'Func/FuncABI.cpp',
                '-o', out/'core.o'], check=True)
subprocess.run(['clang++', *common, out/'core.o', '-o', out/'runtime'], check=True)
subprocess.run([out/'runtime'], check=True)
