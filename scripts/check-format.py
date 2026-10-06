"""Check project-owned C++ files; never rewrite files or traverse dependency/build outputs."""

import pathlib
import shutil
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parent.parent
formatter = shutil.which("clang-format")
if not formatter:
    sys.exit("clang-format missing: python -m pip install clang-format==20.1.8")
version = subprocess.check_output([formatter, "--version"], text=True)
if "version 20.1.8" not in version:
    sys.exit("Expected clang-format 20.1.8; found: " + version.strip())
files = sorted(
    path
    for directory in ["engine", "gameplay", "projects", "tests"]
    for path in (root / directory).rglob("*")
    if path.suffix in {".cpp", ".hpp"}
)
result = subprocess.run(
    [formatter, "--dry-run", "--Werror", *map(str, files)], cwd=root, check=False
)
sys.exit(result.returncode)
