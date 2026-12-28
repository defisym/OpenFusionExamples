"""Build the same four-ABI Android runtime used by Fini, independently of any client."""
from pathlib import Path
import os
import subprocess
import sys

import android_runtime

EXT = android_runtime.EXT
sys.path[:0] = [str(EXT/'_Script'), str(EXT/'_Script/Encryption')]
import FiniNativeTools
import prepare_openssl


def run(command):
    print('+', *command, flush=True)
    subprocess.run(command, stdin=subprocess.DEVNULL, check=True)


def build(output, revision, api):
    sdk = Path(os.environ['ANDROID_HOME'])
    ndk = sdk/'ndk'/revision
    cmake, ninja = FiniNativeTools.find_build_tools(sdk)
    strip = ndk/'toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip'
    work = EXT.parent/'work/mobile-encryption'
    openssl = work/'openssl/android'
    abis = list(android_runtime.ABIS)
    prepare_openssl.prepare('android', openssl, work/'openssl-build', ndk, abis, api)
    shared = android_runtime.build(abis, work/'android', openssl, ndk, cmake, ninja, api, run)
    for folder in shared.values():
        for library in android_runtime.LIBRARIES:
            run([strip, '--strip-unneeded', folder/library])
    notices = {'licenses/OpenSSL.txt': (openssl/'LICENSE.txt').read_bytes(),
               'licenses/NDK-NOTICE.txt': (ndk/'NOTICE').read_bytes(),
               'licenses/NDK-TOOLCHAIN-NOTICE.txt': (ndk/'NOTICE.toolchain').read_bytes()}
    archive = android_runtime.publish(shared, notices, output/'OFEEncryption.zip', include_sources=False)
    android_runtime.runtime_files(archive, abis)


if __name__ == '__main__':
    build(Path(sys.argv[1]), sys.argv[2], int(sys.argv[3]))
