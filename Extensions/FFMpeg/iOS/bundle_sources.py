"""Collect the corresponding upstream sources and notices for the distributed framework."""
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import sys
import tarfile
import urllib.request
import zipfile

root = Path(__file__).resolve().parents[2]
out = Path(sys.argv[1]).resolve()
cache = out/"third-party-sources"
cache.mkdir(parents=True, exist_ok=True)
notices = out/"Notices"
notices.mkdir(exist_ok=True)
sources = {p.read_text().strip() for p in (out/"Fusion-iOS/OFEVideo.xcframework").glob("*/OFEVideo.framework/ffmpeg-source.txt")}
if len(sources) != 1:
    raise ValueError("Missing or inconsistent FFmpeg source versions across framework slices")
version, digest = sources.pop().split()
sdl = json.loads((root/"SDL_Mixer/Android/dependencies.json").read_text())["SDL2"]
archives = []
for name, repo, ref, checksum, license in [
    ("FFmpeg", "FFmpeg/FFmpeg", "refs/tags/n"+version, digest, "COPYING.LGPLv2.1"),
    ("SDL2", sdl["repository"], sdl["revision"], sdl["sha256"], "LICENSE.txt")
]:
    archive = cache/(name+"-"+ref.rsplit("/",1)[-1]+".tar.gz")
    if not archive.exists():
        urllib.request.urlretrieve("https://codeload.github.com/"+repo+"/tar.gz/"+ref, archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != checksum:
        raise ValueError("Unexpected "+name+" source")
    with tarfile.open(archive) as tar:
        entry = next(m for m in tar.getmembers() if m.name.split("/")[1:] == [license])
        (notices/(name+".txt")).write_bytes(tar.extractfile(entry).read())
    archives.append(archive)
spec = importlib.util.spec_from_file_location("crypto", root/"SDL_Mixer/Android/build_crypto_sdk.py")
crypto = importlib.util.module_from_spec(spec)
spec.loader.exec_module(crypto)
openssl, archive, _, _ = crypto.prepare(cache/"crypto")
shutil.copyfile(openssl/"LICENSE.txt", notices/"OpenSSL.txt")
archives.append(archive)
with zipfile.ZipFile(out/"FFMpeg-iOS-dependency-sources.zip", "w") as result:
    for archive in archives:
        result.write(archive, archive.name)
