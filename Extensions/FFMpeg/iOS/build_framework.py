#!/usr/bin/env python3
"""Link one OFEVideo framework slice against the matching iOS static SDKs."""
import argparse
import plistlib
from pathlib import Path
import shutil
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("sdk", choices=("iphoneos","iphonesimulator"))
parser.add_argument("arch", choices=("arm64","x86_64"))
parser.add_argument("media", type=Path)
parser.add_argument("crypto", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
here = Path(__file__).resolve().parent
root = here.parents[1]
fw = args.output.resolve()/"OFEVideo.framework"
(fw/"Headers").mkdir(parents=True, exist_ok=True)
(fw/"Modules").mkdir(exist_ok=True)
shutil.copyfile(here/"OFEVideoPlayer.h", fw/"Headers/OFEVideoPlayer.h")
(fw/"Modules/module.modulemap").write_text('framework module OFEVideo { umbrella header "OFEVideoPlayer.h" export * }\n')
platform = "iPhoneOS" if args.sdk == "iphoneos" else "iPhoneSimulator"
with (fw/"Info.plist").open("wb") as f:
    plistlib.dump(dict(CFBundleIdentifier="org.openfusionexamples.OFEVideo", CFBundleExecutable="OFEVideo",
        CFBundleName="OFEVideo", CFBundlePackageType="FMWK", CFBundleVersion="1", CFBundleShortVersionString="1.0",
        CFBundleSupportedPlatforms=[platform], MinimumOSVersion="17.0"), f)
sdkroot = subprocess.check_output(["xcrun","--sdk",args.sdk,"--show-sdk-path"], text=True).strip()
target = args.arch+"-apple-ios17.0"+("-simulator" if args.sdk=="iphonesimulator" else "")
media, crypto = args.media.resolve(), args.crypto.resolve()
command = ["xcrun", "--sdk", args.sdk, "clang++", "-target", target, "-isysroot", sdkroot,
    "-std=c++20", "-fobjc-arc", "-O2", "-dynamiclib", "-install_name", "@rpath/OFEVideo.framework/OFEVideo",
    "-I"+str(root/"_3rdLib"), "-I"+str(root/"_DeLib"), "-I"+str(media/"include"),
    "-I"+str(media/"include/SDL2"), "-I"+str(crypto/"include"), here/"OFEVideoPlayer.mm",
    root/"_3rdLib/FFMpeg.cpp", root/"_3rdLib/FFMpegAdapter.cpp", "-L"+str(media/"lib")]
command += ["-l"+name for name in ("avformat","avcodec","avfilter","swresample","swscale","avutil","SDL2")]
command += [crypto/"lib/libcrypto.a", "-lz", "-lbz2", "-liconv"]
# Static SDL pulls its iOS platform backends into the framework as well.
for name in ["Foundation", "AVFoundation", "AVFAudio", "AudioToolbox", "CoreGraphics", "CoreVideo",
             "CoreMedia", "VideoToolbox", "CoreAudio", "CoreFoundation", "Security", "UIKit", "QuartzCore",
             "CoreBluetooth", "GameController", "CoreHaptics", "CoreMotion", "Metal", "OpenGLES"]:
    command += ["-framework", name]
# Keep the vendored C/C++ library symbols private when a Fusion host already links SDL or FFmpeg.
for name in ("OFEVideoOptions", "OFEVideoPlayer"):
    for kind in ("CLASS", "METACLASS"):
        command.append("-Wl,-exported_symbol,_OBJC_" + kind + "_$_" + name)
subprocess.run([*command, "-Wl,-dead_strip", "-o", fw/"OFEVideo"], check=True)

shutil.copyfile(args.media/"ffmpeg-source.txt", fw/"ffmpeg-source.txt")
