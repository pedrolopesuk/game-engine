"""Assemble the uncompressed Windows M4.8 sandbox package from a CMake build tree."""

import argparse
import os
import pathlib
import re
import shutil
import subprocess
import sys


def require_file(path: pathlib.Path, purpose: str) -> pathlib.Path:
    if not path.is_file():
        raise RuntimeError(f"required {purpose} is missing: {path}")
    return path


def runtime_dlls(build_dir: pathlib.Path, executable: pathlib.Path) -> list[pathlib.Path]:
    cache = require_file(build_dir / "CMakeCache.txt", "CMake build cache")
    cache_text = cache.read_text(encoding="utf-8", errors="replace")
    compiler_match = re.search(r"^CMAKE_CXX_COMPILER:[^=]+=(.+)$", cache_text, re.MULTILINE)
    if not compiler_match:
        raise RuntimeError(f"cannot find the configured C++ compiler in {cache}")
    compiler_value = compiler_match.group(1)
    if pathlib.Path(compiler_value).name.lower() not in ("cl", "cl.exe"):
        compiler = pathlib.Path(compiler_value)
    else:
        compiler_file = next(build_dir.glob("CMakeFiles/*/CMakeCXXCompiler.cmake"), None)
        if compiler_file is None:
            raise RuntimeError(f"cannot resolve MSVC from build metadata in {build_dir}")
        compiler_match = re.search(r'^set\(CMAKE_CXX_COMPILER "([^"]+)"\)',
                                   compiler_file.read_text(encoding="utf-8", errors="replace"),
                                   re.MULTILINE)
        if not compiler_match:
            raise RuntimeError(f"cannot resolve MSVC compiler from {compiler_file}")
        compiler = pathlib.Path(compiler_match.group(1))
    dumpbin = require_file(compiler.parent / "dumpbin.exe", "MSVC dependency inspection tool")
    inspected = subprocess.run([str(dumpbin), "/dependents", str(executable)],
                               capture_output=True, text=True, check=False)
    if inspected.returncode:
        raise RuntimeError(f"cannot inspect runtime dependencies for {executable}: {inspected.stderr}")

    system_dir = pathlib.Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32"
    redist_root = compiler.parent.parents[5] / "Redist/MSVC"
    redist = {}
    if redist_root.is_dir():
        for candidate in redist_root.glob("*/x64/Microsoft.VC*.CRT/*.dll"):
            redist.setdefault(candidate.name.lower(), candidate)

    copied = []
    unresolved = []
    for name in re.findall(r"^\s+([\w.-]+\.dll)\s*$", inspected.stdout, re.IGNORECASE | re.MULTILINE):
        if name.lower().startswith(("api-ms-win-", "ext-ms-")):
            continue
        if name.lower().endswith("d.dll"):
            # Debug MSVC CRTs are development-only and are not redistributable.
            continue
        runtime = redist.get(name.lower())
        if runtime is not None:
            copied.append(runtime)
        elif (system_dir / name).is_file():
            continue
        else:
            unresolved.append(name)
    if unresolved:
        raise RuntimeError("unresolved non-system runtime dependencies: " + ", ".join(unresolved))
    return copied


def package(build_dir: pathlib.Path, output: pathlib.Path) -> None:
    build_dir = build_dir.resolve(strict=True)
    sandbox = require_file(build_dir / "fps_sandbox.exe", "sandbox executable")
    nav_baker = require_file(build_dir / "fps_package_nav.exe", "navigation package tool")
    project = build_dir / "starter-project"
    require_file(project / "starter.fpsproj", "project manifest")
    require_file(project / "scenes/starter_arena.fps", "startup scene")
    require_file(build_dir / "assets/checker.bmp", "runtime checker texture")
    require_file(build_dir / "assets/default.fpsmat", "engine default material")
    redistributable = runtime_dlls(build_dir, sandbox)
    for shader in ("scene.vert.spv", "scene.frag.spv", "local-shadow.vert.spv", "sky.vert.spv",
                   "sky.frag.spv", "overlay.vert.spv", "overlay.frag.spv", "ui.vert.spv",
                   "ui.frag.spv", "composite.vert.spv", "composite.frag.spv"):
        require_file(build_dir / "shaders" / shader, "compiled shader")

    output = output.resolve()
    if output == build_dir or build_dir in output.parents or output in build_dir.parents:
        raise RuntimeError(f"package output must not contain, be inside, or replace the build directory: {output}")
    if output.exists():
        marker = output / ".fps-package"
        if not marker.is_file():
            raise RuntimeError(f"refusing to replace a directory not created by this packager: {output}")
        shutil.rmtree(output)
    output.mkdir(parents=True)
    shutil.copy2(sandbox, output / sandbox.name)
    for runtime in redistributable:
        shutil.copy2(runtime, output / runtime.name)
    shutil.copytree(build_dir / "shaders", output / "shaders")
    (output / "assets").mkdir()
    shutil.copy2(build_dir / "assets/checker.bmp", output / "assets/checker.bmp")
    shutil.copy2(build_dir / "assets/default.fpsmat", output / "assets/default.fpsmat")
    packaged_project = output / "starter-project"
    shutil.copytree(project, packaged_project)
    subprocess.run([str(nav_baker), str(packaged_project)], check=True)
    require_file(packaged_project / "assets/navigation/scenes/starter_arena.fpsnav",
                 "baked starter navigation data")
    (output / ".fps-package").write_text("fps-sandbox-package-v1\n", encoding="utf-8")
    print(f"Packaged Windows sandbox: {output}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", required=True, type=pathlib.Path)
    parser.add_argument("--output", required=True, type=pathlib.Path)
    arguments = parser.parse_args()
    try:
        package(arguments.build_dir, arguments.output)
        return 0
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"Package failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
