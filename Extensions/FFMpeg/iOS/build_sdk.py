#!/usr/bin/env python3
"""Build the selected FFmpeg and SDL libraries for one Apple SDK on a Mac."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tarfile
import urllib.request

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("sdk", choices=("iphoneos", "iphonesimulator"))
parser.add_argument("arch", choices=("arm64", "x86_64"))
parser.add_argument("prefix", type=Path)
parser.add_argument("--work", type=Path, required=True)
parser.add_argument("--pinned-source", action="store_true", help="Use the checked-in FFmpeg source pin")
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
work = args.work.resolve()
prefix = args.prefix.resolve()
work.mkdir(parents=True, exist_ok=True)
prefix.mkdir(parents=True, exist_ok=True)
sdk = subprocess.check_output(["xcrun", "--sdk", args.sdk, "--show-sdk-path"], text=True).strip()
target = args.arch + "-apple-ios17.0" + ("-simulator" if args.sdk == "iphonesimulator" else "")
jobs = subprocess.check_output(["sysctl", "-n", "hw.logicalcpu"], text=True).strip()

def run(command, cwd=None):
    subprocess.run(list(map(str, command)), cwd=cwd, check=True)

def source(name, url, digest):
    archive = work / (name + ".tar.gz")
    cached = resolver.parent/"out"/("ffmpeg-n"+version+".tar.gz")
    if name.startswith("FFmpeg-") and cached.is_file():
        archive = cached
    if not archive.exists():
        urllib.request.urlretrieve(url, archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
        raise ValueError("Unexpected source hash for " + name)
    output = work / name
    if not output.exists():
        output.mkdir()
        with tarfile.open(archive) as tar:
            tar.extractall(output, filter="data")
    return next(p for p in output.iterdir() if p.is_dir())

resolver = root / "_3rdLib/FFmpeg-build/ResolveFFmpeg.cmake"
resolve = ["cmake"]
if args.pinned_source:
    resolve.append("-DOFE_FFMPEG_PINNED_SOURCE=ON")
version, digest = subprocess.check_output([*resolve, "-P", resolver], text=True).split()
ff = source("FFmpeg-n" + version, "https://codeload.github.com/FFmpeg/FFmpeg/tar.gz/refs/tags/n" + version, digest)
sdl_pin = json.loads((root / "SDL_Mixer/Android/dependencies.json").read_text())["SDL2"]
sdl = source("SDL", "https://codeload.github.com/" + sdl_pin["repository"] + "/tar.gz/" + sdl_pin["revision"], sdl_pin["sha256"])
build = work/("ff-build-n" + version)
build.mkdir(exist_ok=True)
flags = "-target " + target + " -isysroot " + sdk
run([ff/"configure", "--prefix="+str(prefix), "--target-os=darwin", "--arch="+args.arch,
     "--enable-cross-compile", "--cc=clang "+flags, "--cxx=clang++ "+flags, "--objcc=clang "+flags, "--sysroot="+sdk,
     "--as=clang "+flags,
     "--enable-pic", "--enable-static", "--disable-shared", "--disable-autodetect",
     "--disable-debug", "--disable-doc", "--disable-programs", "--disable-avdevice",
     "--disable-encoders", "--disable-muxers", "--disable-filters",
     "--enable-filter=abuffer,abuffersink,atempo,aformat,aresample", "--enable-zlib",
     "--enable-videotoolbox", "--enable-pthreads", "--enable-securetransport", "--disable-x86asm"], build)
run(["cmake", "-S", sdl, "-B", work/"sdl-build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_SYSTEM_NAME=iOS",
     "-DCMAKE_OSX_SYSROOT="+sdk, "-DCMAKE_OSX_ARCHITECTURES="+args.arch,
     "-DCMAKE_OSX_DEPLOYMENT_TARGET=17.0", "-DCMAKE_INSTALL_PREFIX="+str(prefix),
     "-DSDL_SHARED=OFF", "-DSDL_STATIC=ON", "-DSDL_TEST=OFF", "-DSDL_TESTS=OFF"])
run(["cmake", "--build", work/"sdl-build", "--config", "Release", "--parallel", jobs])
run(["cmake", "--install", work/"sdl-build", "--config", "Release"])
run(["make", "-j"+jobs], build)
run(["make", "install"], build)
if "#define CONFIG_H264_VIDEOTOOLBOX_HWACCEL 1" not in (build/"config_components.h").read_text():
    raise RuntimeError("Missing H.264 VideoToolbox support")

(prefix/"ffmpeg-source.txt").write_text(version + " " + digest + "\n")
