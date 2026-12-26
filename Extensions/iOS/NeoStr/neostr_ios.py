"""Generate the NeoStr Fusion extension and an independently owned shared runtime."""
import io
from pathlib import Path
import sys
import zipfile

HERE = Path(__file__).resolve().parent
EXT = HERE.parents[1]
TOOLS = HERE.parent/'Tools'
sys.path[:0] = [str(EXT/'_Script'), str(TOOLS)]
import apple_artifacts
import PackageExtension


def shared_archive(common):
    data = io.BytesIO()
    capi = (EXT/'_DeLib/Encryption/CAPI.h').read_text(encoding='utf-8-sig')
    framework = common/'OFEEncryption.xcframework'
    headers = list(framework.glob('*/OFEEncryption.framework/Headers/CAPI.h'))
    if len(headers) != 2 or any(h.read_text(encoding='utf-8-sig') != capi for h in headers):
        raise ValueError('The Apple framework and the NeoStr client require the same Encryption ABI')
    with zipfile.ZipFile(data, 'w', zipfile.ZIP_DEFLATED) as zipped:
        for file in sorted(framework.rglob('*')):
            if file.is_file():
                zipped.write(file, file.relative_to(common))
        zipped.write(common/'OpenSSL-LICENSE.txt', 'Licenses/OpenSSL-LICENSE.txt')
    apple_artifacts.check_framework(data.getvalue(), 'OFEEncryption')
    return data.getvalue()


def contents(client):
    files = {
        'Classes/Extensions/NeoStrRuntime.h': EXT/'_DeLib/NeoStrRuntime.h',
        'Classes/Extensions/FusionFiles.h': HERE.parent/'Files/FusionFiles.h',
        'configure_neostr_export.py': HERE/'configure_export.py',
        'configure_runtime.py': TOOLS/'configure_runtime.py',
        'xcode_project.py': TOOLS/'xcode_project.py',
        'Licenses/NeoStr/HarfBuzz.txt': client/'HarfBuzz-COPYING.txt',
    }
    for name in ('CRunNeoStr.h', 'CRunNeoStr.m', 'NeoStrAdapter.mm'):
        files['Classes/Extensions/'+name] = HERE/'Runtime'/name
    for sdk in ('iphoneos', 'iphonesimulator'):
        name = f'libNeoStr_{sdk}.a'
        with (client/name).open('rb') as stream:
            if stream.read(8) != b'!<arch>\n' or not stream.read(1):
                raise ValueError('Invalid NeoStr archive for '+sdk)
        files[name] = client/name
    return {name: file.read_bytes() for name, file in files.items()}


def package(folder, common, client):
    shared = shared_archive(common)
    payload = contents(client)
    output = folder/'NeoStr.ext'
    codec = PackageExtension.extension_codec()
    codec.write_extension('NeoStr', payload, output)
    runtime = folder/'OFEEncryption-iOS.zip'
    runtime.write_bytes(shared)
    return output, runtime
