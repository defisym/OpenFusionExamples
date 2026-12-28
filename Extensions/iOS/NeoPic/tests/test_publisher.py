"""Own fixtures only. No Apple binaries are produced by these packaging tests."""
from pathlib import Path
import plistlib
import re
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
    def test_ace_dispatch(self):
        # Read the Windows jump tables, not the order of routine definitions.
        win = (EXT / "NeoPic/Main.cpp").read_text(encoding="utf8")
        android = (EXT / "Android_Gradle/app/src/main/java/Extensions/CRunNeoPic.java").read_text()
        apple = (EXT / "iOS/NeoPic/Runtime/NeoPicAdapter.mm").read_text()
        shared = (EXT / "_DeLib/NeoPic/NeoPicRuntime.cpp").read_text()

        def ids(kind):
            table = win.split(kind + "Jumps[]", 1)[1].split("};", 1)[0]
            return set(range(len(re.findall(r"\b" + kind + r"_\w+,", table))))

        def cases(text):
            return {int(op) for op in re.findall(r"\bcase\s+(\d+):", text)}

        conditions = shared.split("bool Object::Condition")[1].split("double Object::Number")[0]
        numbers = shared.split("double Object::Number")[1].split("std::wstring Object::Text")[0]
        self.assertEqual(cases(conditions) | {0, 5}, ids("Condition"))
        for code, start, end in ((android, "private void dispatch(", "public CValue expression("),
                                 (apple, "- (void)action:", "- (CValue*)expression:")):
            actions, expressions = code.split(start)[1].split(end)
            self.assertEqual(cases(actions), ids("Action"))
            self.assertEqual(cases(expressions) | cases(numbers), ids("Expression"))
            self.assertNotIn("consumeUnsupported", code)
            self.assertIn("generateEvent", code)
            self.assertIn("eventStep", code)
        print("Verified mobile dispatch for 10 conditions, 46 actions and 35 expressions")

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
            self.assertEqual(contents["Helpers/StringListRef.h"], (EXT/"iOS/Helpers/StringListRef.h").read_bytes())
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
