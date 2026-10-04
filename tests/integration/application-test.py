"""Verify observable lifecycle, log persistence, and failure exit codes without a GPU."""

import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

EXECUTABLE = pathlib.Path(sys.argv.pop(1)).resolve()


class ApplicationTests(unittest.TestCase):
    def run_app(self, *arguments, driver="dummy", render=False):
        environment = os.environ.copy()
        environment["SDL_VIDEODRIVER"] = driver
        return subprocess.run(
            [str(EXECUTABLE), *([] if render else ["--no-render"]), *map(str, arguments)],
            capture_output=True,
            text=True,
            timeout=10,
            check=False,
            env=environment,
        )

    def test_startup_shutdown(self):
        result = self.run_app("--frames", "3")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stderr, "")
        events = ["event=startup", "event=initialized", "event=shutdown", "status=success"]
        positions = [result.stdout.index(event) for event in events]
        self.assertEqual(positions, sorted(positions))
        self.assertIn("event=window-created", result.stdout)
        self.assertIn("event=frame-limit-reached", result.stdout)

    def test_help_version_do_not_start_services(self):
        for argument, expected in [("--help", "Usage:"), ("--version", "FPS Engine 0.1.0")]:
            with self.subTest(argument=argument):
                result = self.run_app(argument)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn(expected, result.stdout)
                self.assertNotIn("event=startup", result.stdout)

    def test_invalid_options(self):
        for arguments in [("--unknown",), ("--log-file",), ("--help", "--unknown"),
                          ("--bind", "fire=unknown")]:
            with self.subTest(arguments=arguments):
                result = self.run_app(*arguments)
                self.assertEqual(result.returncode, 2)
                self.assertIn("subsystem=command-line", result.stderr)
                self.assertIn("--help", result.stderr)
                self.assertNotIn("event=startup", result.stdout)

    def test_append_flush_and_release_log(self):
        with tempfile.TemporaryDirectory() as directory:
            log = pathlib.Path(directory) / "session with spaces.log"
            for _ in range(2):
                result = self.run_app("--log-file", log, "--frames", "1")
                self.assertEqual(result.returncode, 0, result.stderr)
            text = log.read_text(encoding="utf-8")
            self.assertEqual(text.count("event=startup"), 2)
            self.assertEqual(text.count("status=success"), 2)
            log.rename(log.with_suffix(".closed"))

    def test_logging_failure_is_actionable(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            for destination in [root / "missing" / "session.log", root]:
                with self.subTest(destination=destination):
                    result = self.run_app("--log-file", destination)
                    self.assertEqual(result.returncode, 1)
                    self.assertIn("logging initialization failed", result.stderr)
                    self.assertNotIn("event=startup", result.stdout)
            self.assertFalse((root / "missing").exists())

    def test_video_failure_unwinds(self):
        result = self.run_app("--frames", "1", driver="fps-engine-nonexistent-driver")
        self.assertEqual(result.returncode, 1)
        self.assertIn("platform video initialization failed", result.stderr)
        self.assertNotIn("event=window-created", result.stdout)
        self.assertNotIn("status=success", result.stdout)
        # A failed process must not leave state that prevents another launch.
        recovery = self.run_app("--frames", "1")
        self.assertEqual(recovery.returncode, 0, recovery.stderr)

    def test_vulkan_failure_does_not_silently_fall_back(self):
        result = self.run_app("--frames", "1", render=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn("platform window creation failed", result.stderr)
        self.assertNotIn("reason=explicit-no-render", result.stdout)
        self.assertNotIn("status=success", result.stdout)

    def test_validation_cannot_be_disabled_by_shell_mode(self):
        result = self.run_app("--require-validation", "--frames", "1")
        self.assertEqual(result.returncode, 2)
        self.assertIn("cannot be combined", result.stderr)


if __name__ == "__main__":
    unittest.main()
