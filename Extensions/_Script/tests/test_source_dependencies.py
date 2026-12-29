"""Run with python -m unittest discover -s Extensions/_Script/tests."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import NativeArtifacts as native
import SourceDependencies as sources


class SourceGraph(unittest.TestCase):
    def test_declared_components_and_diamond(self):
        for component in native.CONFIG["components"]:
            sources.modules([component])
        self.assertEqual(sources.modules(["Fini", "NeoPic", "fini-android"]),
                         ["Extensions/_3rdLib/simpleini", "Extensions/_3rdLib/nlohmann"])
        self.assertEqual(sources.modules(["SDL_Mixer.windows", "FFMpeg.windows"]),
                         ["Extensions/_3rdLib/SDL2", "Extensions/_3rdLib/SDL-Mixer-X",
                          "Extensions/_3rdLib/SoundTouch"])
        self.assertNotIn("Extensions/_3rdLib/SDL2", sources.modules(["mixer-ios", "ffmpeg"]))

    def test_bad_graph_fails_before_checkout(self):
        for child in ["Missing", "A"]:
            config = {"sourceDependencies": {"A": ["B"], "B": [child]}}
            with self.assertRaisesRegex(ValueError, "A -> B -> " + child):
                sources.prepare("A", config=config, git="must-not-run")

    def test_only_consumed_modules_change_native_identity(self):
        before = native.fingerprint("fini-android")
        with patch.dict(native.CONFIG["sourceDependencies"], {"SoundTouch": []}):
            self.assertEqual(native.fingerprint("fini-android"), before)
        with patch.dict(native.CONFIG["sourceDependencies"], {"Json": []}):
            self.assertNotEqual(native.fingerprint("fini-android"), before)

    def test_windows_entry_points(self):
        for project in (sources.ROOT / "Extensions").glob("*/*.vcxproj"):
            text = project.read_bytes()
            if b"SourceDependencies.targets" in text:
                sources.modules([project.stem])
            if project.stem in sources.CONFIG["sourceDependencies"] and any(
                    b"_Script\\" + project.stem.encode() + ext in text for ext in (b".bat", b".py")):
                self.assertIn(b"SourceDependencies.targets", text, project.name)


class Checkout(unittest.TestCase):
    def test_local_gitlinks(self):
        previous = os.environ.get("GIT_ALLOW_PROTOCOL")
        if previous is None:
            self.addCleanup(os.environ.pop, "GIT_ALLOW_PROTOCOL")
        else:
            self.addCleanup(os.environ.__setitem__, "GIT_ALLOW_PROTOCOL", previous)
        os.environ["GIT_ALLOW_PROTOCOL"] = "file"
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder) / "project"
            origin = Path(folder) / "fixture"
            path = "Extensions/header"
            config = {"sourceDependencies": {"Client": [path]}}
            def git(repo, *args):
                return subprocess.check_output(["git", "-C", str(repo), *args], text=True).strip()

            for repo in (root, origin):
                repo.mkdir()
                git(repo, "init", "-q")
            git(origin, "config", "user.name", "Fixture")
            git(origin, "config", "user.email", "fixture@example.org")
            header = origin / "header.h"
            header.write_text("first")
            git(origin, "add", "header.h")
            git(origin, "-c", "commit.gpgsign=false", "commit", "-qm", "first")
            first = git(origin, "rev-parse", "HEAD")
            header.write_text("second")
            git(origin, "-c", "commit.gpgsign=false", "commit", "-qam", "second")
            second = git(origin, "rev-parse", "HEAD")
            git(root, "config", "-f", ".gitmodules", "submodule.test.path", path)
            git(root, "config", "-f", ".gitmodules", "submodule.test.url", origin.as_uri())
            git(root, "add", ".gitmodules")

            def prepare():
                sources.prepare("Client", root=root, config=config)

            with self.assertRaisesRegex(ValueError, "gitlink"):
                prepare()
            git(root, "update-index", "--add", "--cacheinfo", "160000", first, path)
            with ThreadPoolExecutor(2) as pool:
                for task in [pool.submit(prepare), pool.submit(prepare)]:
                    task.result()
            self.assertEqual(git(root / path, "rev-parse", "HEAD"), first)
            git(root, "config", "submodule.test.url", "file:///unreachable")
            prepare()
            git(root, "config", "submodule.test.url", origin.as_uri())
            git(root, "update-index", "--cacheinfo", "160000", second, path)
            prepare()
            self.assertEqual(git(root / path, "rev-parse", "HEAD"), second)
            local = root / path / "header.h"
            local.write_text("uncommitted")
            with self.assertRaisesRegex(ValueError, "Local changes"):
                prepare()
            self.assertEqual(local.read_text(), "uncommitted")
