"""Compile Fini and the shared Android runtime without packaging Java sources."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import traceback

REPO = Path(__file__).resolve().parents[4]
EXT = REPO / 'Extensions'
sys.path[:0] = [str(EXT / '_Script'), str(EXT / 'Android_Gradle/cmake/Encryption')]
import FiniNativeTools
import android_runtime as encryption_runtime

TOOLCHAIN = json.loads(Path(__file__).with_name('toolchain.json').read_text())


def compile_native(a):
    a.build=a.build.resolve();a.build.mkdir(parents=True,exist_ok=True)
    log_path=a.build/'publisher.log'
    def run(cmd):
        command=list(map(str,cmd));print('+',' '.join(command),flush=True)
        with log_path.open('a',encoding='utf-8') as log:
            log.write('+ '+' '.join(command)+'\n');log.flush()
            environment=os.environ.copy()
            environment.setdefault('ANDROID_USER_HOME',str(a.build/'android-user'))
            Path(environment['ANDROID_USER_HOME']).mkdir(parents=True,exist_ok=True)
            result=subprocess.run(command,stdin=subprocess.DEVNULL,stdout=log,stderr=subprocess.STDOUT,env=environment)
        if result.returncode:raise RuntimeError(f'Native tool/build command failed ({result.returncode}); see {log_path}')
    log_path.write_text('Fini publisher: native tool preparation\n',encoding='utf-8')
    try:
        tools=FiniNativeTools.prepare(REPO,TOOLCHAIN,run,sdk=a.sdk,ndk=a.ndk,cmake=a.cmake,ninja=a.ninja,install=not a.no_install_tools)
    except Exception:
        with log_path.open('a',encoding='utf-8') as log:traceback.print_exc(file=log)
        raise
    sdk,ndk,cmake,ninja=(tools[k] for k in ('sdk','ndk','cmake','ninja'))
    (a.build/'toolchain.json').write_text(json.dumps({k:str(v) for k,v in tools.items()},indent=2))
    if a.prepare_only:
        print('Native tools ready:',a.build/'toolchain.json');return
    openssl=a.openssl or (Path(os.environ['FINI_OPENSSL_ROOT']) if os.environ.get('FINI_OPENSSL_ROOT') else None)
    if openssl is None:
        openssl=REPO/'work/mobile-encryption/openssl/android'
        run([sys.executable,EXT/'_Script/Encryption/prepare_openssl.py','--platform','android','--ndk',ndk,'--abis',*a.abis,'--api',str(TOOLCHAIN['native_api']),'--output',openssl,'--work',REPO/'work/mobile-encryption/openssl-build'])
    license_path=a.openssl_license or next((candidate for candidate in [openssl/'LICENSE.txt',openssl/'LICENSE',openssl/'LICENSE.md'] if candidate.is_file()),None)
    if license_path is None:raise RuntimeError('OpenSSL license missing; pass --openssl-license for redistribution')
    licenses={'licenses/OpenSSL.txt':license_path.read_bytes()}
    ndk_notice=ndk/'NOTICE'
    if not ndk_notice.is_file():raise RuntimeError(f'Missing NDK redistribution notice: {ndk_notice}')
    licenses['licenses/NDK-NOTICE.txt']=ndk_notice.read_bytes()
    if (ndk/'NOTICE.toolchain').is_file():licenses['licenses/NDK-TOOLCHAIN-NOTICE.txt']=(ndk/'NOTICE.toolchain').read_bytes()
    common_stages=encryption_runtime.build(a.abis,REPO/'work/mobile-encryption/android',openssl,ndk,cmake,ninja,TOOLCHAIN['native_api'],run)
    abi_dirs={}
    for abi in a.abis:
        prefix=openssl/abi
        if not (prefix/'include/openssl/evp.h').is_file() or not (prefix/'lib/libcrypto.a').is_file():raise RuntimeError(f'Missing target OpenSSL: {prefix}')
        build=a.build/abi
        run([cmake,'-S',EXT/'Android_Gradle/cmake/Fini','-B',build,'-G','Ninja',f'-DCMAKE_MAKE_PROGRAM={ninja}',f'-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake',f'-DANDROID_ABI={abi}',f'-DANDROID_PLATFORM=android-{TOOLCHAIN["native_api"]}','-DANDROID_STL=c++_shared','-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON','-DCMAKE_BUILD_TYPE=Release',f'-DOFE_ENCRYPTION_LIBRARY={(common_stages[abi]/"libofe_encryption.so").resolve()}'])
        run([cmake,'--build',build,'--parallel'])
        stage=a.build/'stage'/abi;stage.mkdir(parents=True,exist_ok=True)
        shutil.copy2(build/'libfini.so',stage/'libfini.so')
        host = next((ndk/'toolchains/llvm/prebuilt').iterdir())
        strip = host/'bin'/('llvm-strip.exe' if os.name == 'nt' else 'llvm-strip')
        for library in (stage/'libfini.so', common_stages[abi]/'libofe_encryption.so', common_stages[abi]/'libc++_shared.so'):
            run([strip, '--strip-unneeded', library])
        abi_dirs[abi]=stage
    return abi_dirs, common_stages, licenses


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('output', type=Path)
    parser.set_defaults(build=REPO/'work/fini-android', sdk=None, ndk=None, cmake=None,
                        ninja=None, no_install_tools=False, prepare_only=False, openssl=None,
                        openssl_license=None, abis=list(encryption_runtime.ABIS))
    args = parser.parse_args()
    os.environ.pop('ANDROID_NDK_HOME', None)
    subprocess.run(['git', 'submodule', 'update', '--init', '--depth', '1',
                    'Extensions/_3rdLib/simpleini', 'Extensions/_3rdLib/nlohmann'], cwd=REPO, check=True)
    clients, common, notices = compile_native(args)
    for abi, folder in clients.items():
        (args.output/abi).mkdir()
        shutil.copyfile(folder/'libfini.so', args.output/abi/'libfini.so')
    encryption_runtime.publish(common, notices, args.output/'OFEEncryption.zip', include_sources=False)
