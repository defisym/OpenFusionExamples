#!/usr/bin/env python3
"""Build the shared encryption core's pinned OpenSSL for one iOS SDK slice."""
import argparse
import importlib.util
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("sdk", choices=("iphoneos", "iphonesimulator"))
parser.add_argument("arch", choices=("arm64", "x86_64"))
parser.add_argument("prefix", type=Path)
parser.add_argument("--work", required=True, type=Path)
args = parser.parse_args()
work = args.work.resolve()
recipe = Path(__file__).resolve().parents[2] / "SDL_Mixer/Android/build_crypto_sdk.py"
spec = importlib.util.spec_from_file_location("openssl_sources", recipe)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
source, _, _, _ = module.prepare(work/"sources")
build = work/"openssl-build"
build.mkdir(exist_ok=True)
target = "ios64-xcrun" if args.sdk == "iphoneos" else "iossimulator-"+args.arch+"-xcrun"
minimum = "-miphoneos-version-min=17.0" if args.sdk == "iphoneos" else "-mios-simulator-version-min=17.0"
subprocess.run(["perl", source/"Configure", target, minimum, "no-shared", "no-module", "no-tests",
                "no-apps", "no-docs", "no-engine", "no-legacy", "--libdir=lib",
                "--prefix="+str(args.prefix.resolve())], cwd=build, check=True)
jobs = subprocess.check_output(["sysctl","-n","hw.logicalcpu"], text=True).strip()
subprocess.run(["make","-j"+jobs,"build_libs"], cwd=build, check=True)
subprocess.run(["make","install_dev"], cwd=build, check=True)
