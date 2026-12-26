"""Prebuild the Func JNI adapter. Fusion exports only Java, consumer rules and prebuilt ELF."""
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

ANDROID = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ANDROID.parent / '_Script'))
from AndroidNative import ABIS, check_elf, native_tools
from PackageExtension import make_zip

JAVA = ('Extensions/CRunFunc.java', '_3rdLib/ObjectBaseClass.java', '_3rdLib/ObjectSelectionClass.java')
LIB = 'libofe_func.so'
RULES = 'app/libs/Func-JNI-rules.jar'
NOTICE = 'licenses/Func/NDK-NOTICE.txt'


def validate(data):
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        expected = {'app/src/main/java/' + name for name in JAVA} | {RULES, NOTICE, 'licenses/Func/LICENSE'}
        expected.update(f'app/src/main/jniLibs/{abi}/{LIB}' for abi in ABIS)
        if set(z.namelist()) != expected or len(z.namelist()) != len(expected) or z.testzip():
            raise ValueError('Invalid Func.zip contents')
        with zipfile.ZipFile(io.BytesIO(z.read(RULES))) as jar:
            if b'Extensions.CRunFunc' not in jar.read('META-INF/proguard/Func.pro'):
                raise ValueError('Missing Func JNI keep rules')
        for abi, machine in zip(ABIS, (183, 40, 3, 62)):
            elf = z.read(f'app/src/main/jniLibs/{abi}/{LIB}')
            if elf[:4] != b'\x7fELF' or int.from_bytes(elf[18:20], 'little') != machine:
                raise ValueError(f'Wrong Func library for {abi}')
            for method in ('signature', 'create', 'destroy', 'invoke'):
                if ('Java_Extensions_CRunFunc_' + method).encode() not in elf:
                    raise ValueError('Missing JNI method: ' + method)


def build(destination):
    ndk, cmake, ninja = native_tools()
    host = next((ndk / 'toolchains/llvm/prebuilt').iterdir())
    suffix = '.exe' if sys.platform == 'win32' else ''
    with tempfile.TemporaryDirectory(prefix='func-android-') as temp:
        stage = Path(temp)
        app = stage / 'app/src/main'
        for name in JAVA:
            path = app / 'java' / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes((ANDROID / 'app/src/main/java' / name).read_bytes())
        (stage / RULES).parent.mkdir(parents=True)
        with zipfile.ZipFile(stage / RULES, 'w') as jar:
            jar.writestr('META-INF/proguard/Func.pro', '-keep class Extensions.CRunFunc { *; }\n')
        (stage / NOTICE).parent.mkdir(parents=True)
        (stage / NOTICE).write_bytes((ndk / 'NOTICE').read_bytes())
        (stage / 'licenses/Func/LICENSE').write_bytes((ANDROID.parents[1] / 'LICENSE').read_bytes())
        for abi, (_, machine) in ABIS.items():
            build_dir = ANDROID / '_NativeBuild/Func' / abi
            subprocess.run([cmake, '-S', Path(__file__).parent, '-B', build_dir, '-G', 'Ninja',
                            f'-DCMAKE_MAKE_PROGRAM={ninja}', f'-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake',
                            '-DCMAKE_BUILD_TYPE=Release', '-DANDROID_STL=c++_static', '-DANDROID_PLATFORM=android-21',
                            '-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON', f'-DANDROID_ABI={abi}'], check=True)
            subprocess.run([cmake, '--build', build_dir, '--target', 'ofe_func'], check=True)
            library = app / 'jniLibs' / abi / LIB
            library.parent.mkdir(parents=True)
            subprocess.run([host / 'bin' / ('llvm-strip' + suffix), '--strip-unneeded', '-o', library, build_dir / LIB], check=True)
            dependencies = check_elf(library, host / 'bin' / ('llvm-readelf' + suffix), machine)
            if set(dependencies) - {'libm.so', 'libc.so', 'libdl.so', 'liblog.so', 'libandroid.so'}:
                raise ValueError(f'Unexpected Func dependencies: {dependencies}')
        archive = stage.parent / (stage.name + '.zip')
        try:
            make_zip(stage, archive)
            data = archive.read_bytes()
            validate(data)
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(data)
        finally:
            archive.unlink(missing_ok=True)


if __name__ == '__main__':
    build(Path(sys.argv[1]))
