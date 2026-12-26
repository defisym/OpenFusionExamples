"""Package the verified archives with the current Fusion source adapter."""
from pathlib import Path
import struct
import sys

IOS = Path(__file__).resolve().parents[1]
EXT = IOS.parent
sys.path.insert(0, str(EXT / '_Script'))
from PackageExtension import extension_codec

LIBRARIES = {'libFuncCore_iphoneos.a': 2, 'libFuncCore_iphonesimulator.a': 7}


def verify_archive(data, platform):
    if not data.startswith(b'!<arch>\n') or b'_ofe_func_invoke' not in data:
        raise ValueError('Missing Func ABI or invalid static archive')
    pos = 8
    platforms = set()
    while pos < len(data):
        header = data[pos:pos+60]
        if header[58:] != b'\x60\n':
            raise ValueError('Malformed Func archive header')
        size = int(header[48:58])
        start = pos + 60
        end = start + size
        if size <= 0 or end > len(data):
            raise ValueError('Truncated Func archive')
        if header.startswith(b'#1/'):
            start += int(header[3:16])
        pos = end + (end & 1)
        if data[start:start+4] != b'\xcf\xfa\xed\xfe':
            continue
        cpu, _, kind, commands = struct.unpack_from('<4I', data, start+4)
        if cpu != 0x0100000c or kind != 1:
            raise ValueError('Expected arm64 Mach-O object')
        cursor = start+32
        for _ in range(commands):
            command, length = struct.unpack_from('<2I', data, cursor)
            if length < 8 or cursor + length > end:
                raise ValueError('Invalid Mach-O load command')
            if command == 0x32:  # LC_BUILD_VERSION
                platforms.add(struct.unpack_from('<I', data, cursor+8)[0])
            cursor += length
    if platforms != {platform}:
        raise ValueError(f'Wrong Func SDK: expected {platform}, got {platforms}')


def sources():
    runtime = IOS / 'Func/Runtime'
    prefix = 'Classes/Extensions/'
    files = {prefix + n: (runtime / n).read_bytes() for n in ('CRunFunc.h', 'CRunFunc.m', 'FuncRuntime.mm')}
    files[prefix + 'FuncABI.h'] = (EXT / 'Func/FuncABI.h').read_bytes()
    for name in ('ObjectBase.h', 'ObjectSelection.h'):
        files['Helpers/' + name] = (IOS / 'Helpers' / name).read_bytes()
    files['Func-LICENSE.txt'] = (EXT.parent / 'LICENSE').read_bytes()
    return files


def validate(data):
    codec = extension_codec()
    files = codec.read_extension(data)
    expected = sources()
    if set(files) != set(expected) | set(LIBRARIES) | {'project.txt'}:
        raise ValueError('Unexpected Func.ext payload')
    for name, source in expected.items():
        if files[name].replace(b'\r\n', b'\n') != source.replace(b'\r\n', b'\n'):
            raise ValueError('Stale Func source: ' + name)
    if files['project.txt'] != codec.project_metadata('Func', files):
        raise ValueError('Invalid Func project metadata')
    for name, platform in LIBRARIES.items():
        verify_archive(files[name], platform)


def build(native, destination):
    files = sources()
    for name, platform in LIBRARIES.items():
        files[name] = (native / name).read_bytes()
        verify_archive(files[name], platform)
    extension_codec().write_extension('Func', files, destination)
    validate(destination.read_bytes())
