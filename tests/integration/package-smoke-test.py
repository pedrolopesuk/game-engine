"""Build a relocatable package and check startup plus missing-project-file diagnostics."""

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest


PACKAGER, EXECUTABLE, NAV_BAKER, BUILD_DIR, SOURCE_DIR = map(pathlib.Path, sys.argv[1:6])
sys.argv = [sys.argv[0]]
PACKAGER = PACKAGER.resolve()
EXECUTABLE = EXECUTABLE.resolve()
NAV_BAKER = NAV_BAKER.resolve()
BUILD_DIR = BUILD_DIR.resolve()
SOURCE_DIR = SOURCE_DIR.resolve()


class PackageSmokeTests(unittest.TestCase):
    def test_package_is_relocatable_and_reports_missing_project_files(self):
        with tempfile.TemporaryDirectory(prefix="fps-package-smoke-") as temporary:
            root = pathlib.Path(temporary)
            output = root / "relocated package"
            package = subprocess.run(
                [sys.executable, str(PACKAGER), "--build-dir", str(BUILD_DIR), "--output", str(output)],
                capture_output=True,
                text=True,
                timeout=30,
                check=False,
            )
            self.assertEqual(package.returncode, 0, package.stdout + package.stderr)
            self.assertTrue((output / "fps_sandbox.exe").is_file())
            for shader in (
                "scene.vert.spv", "scene.frag.spv", "shadow.vert.spv", "local-shadow.vert.spv", "sky.vert.spv",
                "sky.frag.spv", "overlay.vert.spv", "overlay.frag.spv", "ui.vert.spv",
                "ui.frag.spv", "composite.vert.spv", "composite.frag.spv",
            ):
                with self.subTest(shader=shader):
                    self.assertTrue((output / "shaders" / shader).is_file())
            cache_text = (BUILD_DIR / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
            if "CMAKE_BUILD_TYPE:STRING=Release" in cache_text:
                self.assertTrue((output / "msvcp140.dll").is_file(), "Release MSVC CRT is packaged")
                self.assertTrue((output / "vcruntime140.dll").is_file(), "Release MSVC CRT is packaged")
            project = output / "starter-project"
            required = [
                "starter.fpsproj",
                "scenes/starter_arena.fps",
                "assets/player.cfg",
                "assets/bot.cfg",
                "assets/audio/rifle-shot.wav",
                "assets/audio/signal-loop.wav",
                "assets/gameobjects/animated-flag.fpsmesh",
                "assets/navigation/scenes/starter_arena.fpsnav",
            ]
            for relative in required:
                with self.subTest(relative=relative):
                    self.assertTrue((project / relative).is_file(), f"missing packaged {relative}")
            self.assertFalse((output / "fps_editor.exe").exists())

            environment = os.environ.copy()
            environment["SDL_VIDEODRIVER"] = "dummy"
            log_file = root / "run.log"
            started = subprocess.run(
                [str(output / "fps_sandbox.exe"), "--no-render", "--frames", "2",
                 "--log-file", str(log_file)],
                cwd=root,
                env=environment,
                capture_output=True,
                text=True,
                timeout=15,
                check=False,
            )
            self.assertEqual(started.returncode, 0, started.stdout + started.stderr)
            self.assertIn("subsystem=project event=loaded", started.stdout)
            self.assertIn("event=frame-limit-reached", started.stdout)
            self.assertNotIn(str(SOURCE_DIR), started.stdout + started.stderr)
            self.assertTrue(log_file.is_file())

            protected = root / "user-content"
            protected.mkdir()
            sentinel = protected / "keep.txt"
            sentinel.write_text("preserve", encoding="utf-8")
            refused = subprocess.run(
                [sys.executable, str(PACKAGER), "--build-dir", str(BUILD_DIR), "--output",
                 str(protected)],
                capture_output=True,
                text=True,
                timeout=15,
                check=False,
            )
            self.assertEqual(refused.returncode, 1)
            self.assertIn("refusing to replace", refused.stderr)
            self.assertEqual(sentinel.read_text(encoding="utf-8"), "preserve")

            missing_build = subprocess.run(
                [sys.executable, str(PACKAGER), "--build-dir", str(root / "absent-build"),
                 "--output", str(root / "failed-package")],
                capture_output=True,
                text=True,
                timeout=15,
                check=False,
            )
            self.assertEqual(missing_build.returncode, 1)
            self.assertIn("Package failed", missing_build.stderr)
            self.assertFalse((root / "failed-package").exists())

            scene = project / "scenes/starter_arena.fps"
            hidden_scene = scene.with_suffix(".hidden")
            scene.rename(hidden_scene)
            missing = subprocess.run(
                [str(output / "fps_sandbox.exe"), "--no-render", "--frames", "1"],
                cwd=root,
                env=environment,
                capture_output=True,
                text=True,
                timeout=15,
                check=False,
            )
            self.assertEqual(missing.returncode, 1)
            self.assertIn("startup scene is missing", missing.stderr)
            self.assertIn("starter_arena.fps", missing.stderr)
            hidden_scene.rename(scene)

            manifest = project / "starter.fpsproj"
            hidden_manifest = manifest.with_suffix(".hidden")
            manifest.rename(hidden_manifest)
            missing_manifest = subprocess.run(
                [str(output / "fps_sandbox.exe"), "--no-render", "--frames", "1"],
                cwd=root,
                env=environment,
                capture_output=True,
                text=True,
                timeout=15,
                check=False,
            )
            self.assertEqual(missing_manifest.returncode, 1)
            self.assertIn("project manifest is missing", missing_manifest.stderr)
            hidden_manifest.rename(manifest)


if __name__ == "__main__":
    unittest.main()
