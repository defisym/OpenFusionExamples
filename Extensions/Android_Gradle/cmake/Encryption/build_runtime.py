"""Hosted producer for a clean Android build when OFEEncryption isn't installed."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

import android_runtime
sys.path.insert(0, str(android_runtime.EXT/'_Script/Encryption'))
from prepare_openssl import prepare


def main():
    work, out = map(Path, sys.argv[1:3])
    ndk = Path(os.environ['ANDROID_HOME'])/'ndk'/'28.2.13676358'
    abis = list(android_runtime.ABIS)
    crypto = work/'openssl'
    prepare('android', crypto, work/'source', ndk, abis, 26)
    def run(command):
        subprocess.run(command, check=True)
    libs = android_runtime.build(abis, work/'native', crypto, ndk, shutil.which('cmake'),
                                 shutil.which('ninja'), 26, run)
    # Match the stripped NDK runtime already shipped by other Fusion clients.
    strip = ndk/'toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip'
    for directory in libs.values():
        for name in ('libofe_encryption.so', 'libc++_shared.so'):
            run([strip, '--strip-unneeded', directory/name])
    licenses = {'licenses/OpenSSL.txt': (crypto/'LICENSE.txt').read_bytes()}
    for notice in ('NOTICE', 'NOTICE.toolchain'):
        if (ndk/notice).is_file():
            licenses['licenses/NDK-'+notice+'.txt'] = (ndk/notice).read_bytes()
    android_runtime.publish(libs, licenses, out/'OFEEncryption.zip')


if __name__ == '__main__':
    main()
