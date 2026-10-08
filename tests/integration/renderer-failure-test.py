"""Opt-in GPU failure/recovery checks; environment overrides apply only to child processes."""

import os
import pathlib
import subprocess
import shutil
import sys
import tempfile
import unittest

EXECUTABLE = pathlib.Path(sys.argv.pop(1)).resolve()


class RendererFailureTests(unittest.TestCase):
    def launch(self, *arguments, overrides=None):
        environment = os.environ.copy()
        environment.pop("SDL_VIDEODRIVER", None)
        if overrides:
            environment.update(overrides)
        return subprocess.run(
            [str(EXECUTABLE), "--frames", "3", *arguments],
            env=environment, capture_output=True, text=True, timeout=15, check=False,
        )

    def test_missing_validation_fails_strict_but_normal_rendering_remains_real(self):
        with tempfile.TemporaryDirectory() as directory:
            # VK_LAYER_PATH replaces explicit-layer discovery without uninstalling the SDK.
            overrides = {"VK_LAYER_PATH": directory, "VK_ADD_LAYER_PATH": ""}
            strict = self.launch("--require-validation", overrides=overrides)
            self.assertEqual(strict.returncode, 1, strict.stdout + strict.stderr)
            self.assertIn("validation required but unavailable", strict.stderr)
            self.assertNotIn("status=success", strict.stdout)
            # Optimized builds only request validation when asked (FPS_ENGINE_VULKAN_VALIDATION);
            # a soft request must still fall back to real rendering with a warning.
            normal = self.launch(overrides={**overrides, "FPS_ENGINE_VULKAN_VALIDATION": "1"})
            self.assertEqual(normal.returncode, 0, normal.stdout + normal.stderr)
            self.assertIn("event=validation-unavailable", normal.stdout)
            self.assertIn("event=initialized api=Vulkan", normal.stdout)
            self.assertRegex(normal.stdout, r"event=shutdown presented=[1-9][0-9]*")
            self.assertNotIn("reason=explicit-no-render", normal.stdout)

    def test_missing_loader_fails_without_fallback_and_next_launch_recovers(self):
        with tempfile.TemporaryDirectory() as directory:
            missing = pathlib.Path(directory) / "missing-vulkan-loader.dll"
            failed = self.launch(overrides={"SDL_VULKAN_LIBRARY": str(missing)})
            self.assertEqual(failed.returncode, 1, failed.stdout + failed.stderr)
            self.assertIn("platform window creation failed", failed.stderr)
            self.assertNotIn("status=success", failed.stdout)
            recovered = self.launch("--require-validation")
            self.assertEqual(recovered.returncode, 0, recovered.stdout + recovered.stderr)
            self.assertIn("event=validation-enabled", recovered.stdout)
            self.assertIn("status=success", recovered.stdout)

    def test_missing_and_invalid_shader_are_actionable(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            executable = root / EXECUTABLE.name
            shutil.copy2(EXECUTABLE, executable)
            shutil.copytree(EXECUTABLE.parent / "starter-project", root / "starter-project")
            environment = os.environ.copy()
            environment.pop("SDL_VIDEODRIVER", None)
            for create_invalid in [False, True]:
                if create_invalid:
                    (root / "shaders").mkdir()
                    (root / "shaders" / "scene.vert.spv").write_bytes(b"invalid shader")
                result = subprocess.run([str(executable), "--frames", "1"], env=environment,
                                        capture_output=True, text=True, timeout=15, check=False)
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("SPIR-V" if create_invalid else "shader missing", result.stderr)
                self.assertIn("fps_shaders", result.stderr)
                self.assertNotIn("status=success", result.stdout)

    def test_missing_invalid_texture_and_recovery(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            executable = root / EXECUTABLE.name
            shutil.copy2(EXECUTABLE, executable)
            shutil.copytree(EXECUTABLE.parent / "starter-project", root / "starter-project")
            shutil.copytree(EXECUTABLE.parent / "shaders", root / "shaders")
            shutil.copytree(EXECUTABLE.parent / "assets", root / "assets",
                            ignore=shutil.ignore_patterns("checker.bmp"))
            environment = os.environ.copy()
            environment.pop("SDL_VIDEODRIVER", None)
            texture = root / "assets" / "checker.bmp"
            for invalid in [False, True]:
                if invalid:
                    texture.write_bytes(b"invalid BMP" * 10)
                result = subprocess.run([str(executable), "--frames", "1", "--require-validation"],
                                        env=environment, capture_output=True, text=True,
                                        timeout=15, check=False)
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("asset image load failed", result.stderr)
                self.assertIn("unsupported BMP" if invalid else "missing asset", result.stderr)
                self.assertIn("fps_assets", result.stderr)
                self.assertNotIn("status=success", result.stdout)
                self.assertNotIn("event=vulkan-validation", result.stdout)
            shutil.copy2(EXECUTABLE.parent / "assets" / "checker.bmp", texture)
            recovered = subprocess.run([str(executable), "--frames", "3", "--require-validation"],
                                       env=environment, capture_output=True, text=True,
                                       timeout=15, check=False)
            self.assertEqual(recovered.returncode, 0, recovered.stdout + recovered.stderr)
            self.assertIn("event=texture-uploaded", recovered.stdout)
            self.assertIn("validation-errors=0 validation-warnings=0", recovered.stdout)
            self.assertIn("status=success", recovered.stdout)

    def test_invalid_player_tuning_unwinds_and_recovers(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            executable = root / EXECUTABLE.name
            shutil.copy2(EXECUTABLE, executable)
            shutil.copytree(EXECUTABLE.parent / "starter-project", root / "starter-project")
            shutil.copytree(EXECUTABLE.parent / "shaders", root / "shaders")
            shutil.copytree(EXECUTABLE.parent / "assets", root / "assets")
            tuning = root / "starter-project" / "assets" / "player.cfg"
            valid = tuning.read_text(encoding="utf-8")
            environment = os.environ.copy()
            environment.pop("SDL_VIDEODRIVER", None)
            for contents in ["version=999\n", valid.replace("jump-speed=5", "jump-speed=nan")]:
                tuning.write_text(contents, encoding="utf-8")
                result = subprocess.run([str(executable), "--frames", "1", "--require-validation"],
                                        env=environment, capture_output=True, text=True,
                                        timeout=15, check=False)
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("player configuration failed", result.stderr)
                self.assertIn("assets/player.cfg", result.stderr)
                self.assertNotIn("status=success", result.stdout)
                self.assertIn("validation-errors=0 validation-warnings=0", result.stdout)
            tuning.write_text(valid, encoding="utf-8")
            recovered = subprocess.run([str(executable), "--frames", "3", "--require-validation"],
                                       env=environment, capture_output=True, text=True,
                                       timeout=15, check=False)
            self.assertEqual(recovered.returncode, 0, recovered.stdout + recovered.stderr)
            self.assertIn("subsystem=project event=loaded", recovered.stdout)
            self.assertIn("subsystem=renderer event=shutdown", recovered.stdout)


if __name__ == "__main__":
    unittest.main()
