"""Validate the actual release and failure modes using the same verified CI inputs as RunOnly."""
from pathlib import Path
import hashlib
import io
import sys
import tempfile
import zipfile

ext=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ext/'_Script'))
import StringSplitter as release
from StringSplitter import android, ios, NativeArtifacts, FILES, TARGETS, WINDOWS, APPLE, ANDROID


def expect_failure(callback):
    try:
        callback()
    except (ValueError, OSError, RuntimeError, zipfile.BadZipFile):
        return
    raise AssertionError('Malformed inputs were accepted')


def audit(path):
    with zipfile.ZipFile(path) as archive:
        assert set(archive.namelist()) == {*TARGETS,release.HELP,
                *('Examples/StringSpliter/'+item for item in release.EXAMPLES)}
        assert all(archive.read(name) == (FILES/name).read_bytes() for name in archive.namelist())
        android.verify(io.BytesIO(archive.read(ANDROID)))
        apple=ios.make_ext.read_extension(archive.read(APPLE))
        assert len(apple['project.txt'].split(b'\0')) == 7
        assert b'CRunStringSplitter.mm' in apple['project.txt']
        assert apple['OFEStringSplitter/_DeLib/Split.cpp'] == (ext/'_DeLib/Split.cpp').read_bytes()
        assert apple['OFEStringSplitter/StringSplitter/Events.h'] == (ext/'StringSplitter/Events.h').read_bytes()
        assert len([name for name in apple if name.endswith('.framework/OFEEncryption')])==2
        assert all('RuntimeAPI' not in name and 'CObject.h' not in name for name in apple)
        with zipfile.ZipFile(io.BytesIO(archive.read(ANDROID))) as client:
            assert len([p for p in client.namelist() if p.endswith('.so')])==12
            with tempfile.TemporaryDirectory() as tmp:
                other=Path(tmp)/'Fini.zip'
                with zipfile.ZipFile(other,'w') as conflict:
                    conflict.writestr('app/src/main/jniLibs/arm64-v8a/libofe_encryption.so',b'wrong')
                expect_failure(lambda: android.check_shared(io.BytesIO(archive.read(ANDROID)),Path(tmp)))
    print('Verified release, four ABI sets, iOS adapter, framework slices and conflict rejection')


def hosted():
    # CI has no licensed Windows editor SDK. Its packaging inputs are the two
    # tracked MFX files. Only the local RunOnly build recompiles these modules.
    cache=release.cache_path()
    for component in ('encryption-android','encryption-ios'):
        key=NativeArtifacts.fingerprint(component)
        path=cache/('native-'+component+'-'+key)
        (cache/component).rename(path)
        NativeArtifacts.verify(path,component,key)
    with tempfile.TemporaryDirectory() as tmp:
        fusion=Path(tmp)
        for name in TARGETS:
            (fusion/name).parent.mkdir(parents=True,exist_ok=True)
        release.release(fusion,*(FILES/p for p in WINDOWS))
        assert all((fusion/name).read_bytes()==(FILES/name).read_bytes() for name in TARGETS)
        audit(release.OUTPUT)
        before=hashlib.sha256(release.OUTPUT.read_bytes()).digest()
        expect_failure(lambda:release.release(fusion,FILES/WINDOWS[0],FILES/WINDOWS[0]))
        assert before==hashlib.sha256(release.OUTPUT.read_bytes()).digest()


if __name__ == '__main__':
    if '--hosted' in sys.argv:
        hosted()
    else:
        audit(release.OUTPUT)
