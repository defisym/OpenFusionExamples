"""Own fixtures only. No Apple binaries are produced by these packaging tests."""
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile
import unittest

EXT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(EXT / "_Script"))
sys.path.insert(0, str(EXT / "iOS/Fini"))
import NeoPic
import generate_project
from xcode_project import Project, render


class Publisher(unittest.TestCase):
    def test_handoff(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for sdk in ("iphoneos", "iphonesimulator"):
                (folder / f"libNeoPic_{sdk}.a").write_bytes(b"!<arch>\nfixture")
            header = folder / "OFENeoPic.h"
            header.write_bytes((NeoPic.IOS / "Runtime/OFENeoPic.h").read_bytes())
            (folder / "nlohmann-LICENSE.txt").write_text("fixture")
            output = folder / "NeoPic.ext"
            NeoPic.write_ios(folder, output)
            previous = output.read_bytes()
            header.write_bytes(b"mismatch")
            with self.assertRaisesRegex(ValueError, "header mismatch"):
                NeoPic.write_ios(folder, output)
            self.assertEqual(previous, output.read_bytes())
            contents = NeoPic.PackageExtension.extension_codec().read_extension(previous)
            self.assertIn(b"NeoPicAdapter.mm in Sources", contents["project.txt"])
            self.assertFalse(any("OFEEncryption.framework" in key for key in contents))
            for key in ("configure_neopic_export.py", "configure_encrypted.py", "xcode_project.py"):
                (folder / key).write_bytes(contents[key])
            bundle = folder / "Test.xcodeproj"
            bundle.mkdir()
            model = generate_project.build_model()
            objects = model["objects"]
            app = objects[generate_project.uid("Fini")]
            app.update(name="Test", productType="com.apple.product-type.application")
            objects[generate_project.uid("product")]["path"] = "Test.app"
            project = bundle / "project.pbxproj"
            project.write_text(render(model))
            source = folder / "OFEEncryption.xcframework"
            libraries = []
            for variant in ("device", "simulator"):
                framework = source / variant / "OFEEncryption.framework"
                framework.mkdir(parents=True)
                (framework / "OFEEncryption").write_bytes(b"fixture")
                item = dict(LibraryIdentifier=variant, SupportedPlatform="ios",
                            LibraryPath=framework.name, SupportedArchitectures=["arm64"])
                if variant == "simulator":
                    item["SupportedPlatformVariant"] = variant
                libraries.append(item)
            (source / "Info.plist").write_bytes(plistlib.dumps({"AvailableLibraries": libraries}))
            cmd = [sys.executable, "-B", folder / "configure_neopic_export.py", bundle, "--common", source]
            subprocess.run(cmd, check=True)
            first = project.read_bytes()
            subprocess.run(cmd, check=True)
            self.assertEqual(first, project.read_bytes())
            parsed = Project(first.decode())
            self.assertIn(b"-lNeoPic_iphoneos", first)
            self.assertIn(b"-lNeoPic_iphonesimulator", first)
            self.assertNotIn(b"-lFini_iphoneos", first)
            self.assertEqual(sum(parsed.plain(k).get("isa") == "PBXCopyFilesBuildPhase"
                                 for k in parsed.objects), 1)


if __name__ == "__main__":
    unittest.main()
