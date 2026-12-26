"""Build and validate the Android client. Fusion keeps its own Gradle templates."""
import hashlib
import io
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
EXT = ROOT.parent
sys.path[:0] = [str(EXT/'_Script'), str(HERE.parent/'Encryption')]
import android_runtime
import FiniNativeTools
import HarfBuzzGPU


def run(command):
    print('+', *command, flush=True)
    subprocess.run(list(map(str,command)),check=True)


def package(folder, config, work, common, source=None):
    tools = FiniNativeTools.prepare(EXT.parent, config, run)
    ndk,cmake,ninja = (tools[k] for k in ('ndk','cmake','ninja'))
    hb = HarfBuzzGPU.source(source or work/'harfbuzz')
    print('Android NDK',ndk,'API',config['native_api'],flush=True)
    print('Checking OFEEncryption v1',common,flush=True)
    folder.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        stage = Path(temp)
        (stage/'app').mkdir()
        android_runtime.install_once(common,stage)
        # A Fusion export only expands ZIPs for extensions used by the app.
        # Ship the common install command alongside the exported Gradle project.
        payload = {'tools/neostr/android_runtime.py': Path(android_runtime.__file__).read_bytes()}
        for name in ('Extensions/CRunNeoStr.java','_DeLib/FusionStorage.java','_DeLib/NeoStrTexture.java'):
            key = 'app/src/main/java/'+name
            payload[key] = (ROOT/key).read_bytes()
        rules = io.BytesIO()
        with zipfile.ZipFile(rules,'w') as jar:
            jar.writestr(zipfile.ZipInfo('META-INF/proguard/NeoStr.pro'),
                '-keep class Extensions.CRunNeoStr { *; }\n-keep class Extensions.CRunNeoStr$* { *; }\n')
        payload['app/libs/NeoStr-JNI-rules.jar'] = rules.getvalue()
        payload['licenses/NeoStr/HarfBuzz.txt'] = (hb/'COPYING').read_bytes()
        for abi in config['abis']:
            dep = stage/'app/src/main/jniLibs'/abi
            for lib in ('libofe_encryption.so','libc++_shared.so'):
                android_runtime.validate_elf(dep/lib,abi)
            build = work/'run'/abi
            hb_build = work/'hb'/abi
            args = ['-G','Ninja',f'-DCMAKE_MAKE_PROGRAM={ninja}',
                    f'-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake',
                    f'-DANDROID_ABI={abi}',f"-DANDROID_PLATFORM=android-{config['native_api']}",
                    '-DANDROID_STL=c++_shared','-DCMAKE_BUILD_TYPE=Release']
            run([cmake,'-S',hb,'-B',hb_build,*args,*HarfBuzzGPU.OPTIONS])
            run([cmake,'--build',hb_build,'--parallel','3','--target','harfbuzz-gpu','harfbuzz'])
            run([cmake,'-S',HERE,'-B',build,*args,f'-DHB_SOURCE={hb}',f'-DHB_BUILD={hb_build}',
                 f'-DENCRYPTION_DIR={dep}'])
            run([cmake,'--build',build,'--parallel','2'])
            lib = build/'libofe_neostr.so'
            android_runtime.validate_elf(lib,abi)
            host = {'Windows':'windows-x86_64','Linux':'linux-x86_64','Darwin':'darwin-x86_64'}[platform.system()]
            bin_dir=ndk/'toolchains/llvm/prebuilt'/host/'bin'
            strip = bin_dir/('llvm-strip.exe' if os.name=='nt' else 'llvm-strip')
            packed = stage/abi/'libofe_neostr.so'
            packed.parent.mkdir()
            run([strip,'--strip-unneeded',lib,'-o',packed])
            android_runtime.validate_elf(packed,abi)
            readelf = bin_dir/('llvm-readelf.exe' if os.name=='nt' else 'llvm-readelf')
            symbols = subprocess.check_output([readelf,'-d','--dyn-syms','--wide',packed],text=True)
            if not all(x in symbols for x in ['libofe_encryption.so','libc++_shared.so','libGLESv3.so',
                    'UND Encryption_DecryptBuffer','Java_Extensions_CRunNeoStr_call']) or 'libcrypto.so' in symbols:
                raise ValueError(f'Unexpected JNI or dependency table: {lib}')
            payload[f'app/src/main/jniLibs/{abi}/libofe_neostr.so'] = packed.read_bytes()
        payload['NeoStr-manifest.json'] = json.dumps({'abis': config['abis'], 'requires':['OFEEncryption/1'],
            'harfbuzz':HarfBuzzGPU.REVISION,'sha256':{k:hashlib.sha256(v).hexdigest() for k,v in payload.items()}},
            indent=2).encode()
        output = folder/'NeoStr.zip'
        with zipfile.ZipFile(output,'w',zipfile.ZIP_DEFLATED) as archive:
            for name,data in payload.items():
                archive.writestr(zipfile.ZipInfo(name), data, compress_type=zipfile.ZIP_DEFLATED)
        with zipfile.ZipFile(output) as archive:
            if archive.testzip() or set(archive.namelist())!=set(payload):
                raise ValueError('Incomplete NeoStr Android package')
        shutil.copyfile(common,folder/common.name)
        return output, folder/common.name


def install_common(folder, project):
    with zipfile.ZipFile(folder/'NeoStr.zip') as archive:
        hashes = json.loads(archive.read('NeoStr-manifest.json'))['sha256']
        for name, digest in hashes.items():
            if name.startswith('app/') and hashlib.sha256((project/name).read_bytes()).hexdigest() != digest:
                raise ValueError('Exported NeoStr file is stale: '+name)
    android_runtime.install_once(folder/'OFEEncryption.zip', project)
