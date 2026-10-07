#!/usr/bin/env python3
"""Reject runtime targets whose transitive CMake link graph reaches editor modules."""

import argparse
from pathlib import Path
import sys


def parse_graph(path: Path) -> dict[str, tuple[str, list[str]]]:
    graph = {}
    for line_number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if not line:
            continue
        parts = line.split("|", 2)
        if len(parts) != 3:
            raise ValueError(f"{path}:{line_number}: expected target|domain|links")
        target, domain, raw_links = parts
        links = [link for link in raw_links.split(";") if link and "$<" not in link]
        graph[target] = (domain, links)
    return graph


def violations(graph: dict[str, tuple[str, list[str]]], roots: list[str]) -> list[str]:
    errors = []
    for root in roots:
        if root not in graph:
            errors.append(f"runtime target '{root}' is missing from the CMake target graph")
            continue
        pending = [root]
        visited = set()
        while pending:
            target = pending.pop()
            if target in visited or target not in graph:
                continue
            visited.add(target)
            domain, links = graph[target]
            if domain == "Editor":
                errors.append(f"runtime target '{root}' links editor-only module '{target}'")
                break
            pending.extend(links)
    return errors


def run_self_test() -> None:
    valid = {"sandbox": ("Runtime", ["game"]), "game": ("Runtime", [])}
    if violations(valid, ["sandbox"]):
        raise RuntimeError("valid runtime-only target graph was rejected")
    invalid = {
        "sandbox": ("Runtime", ["game"]),
        "game": ("Runtime", ["editor-widgets"]),
        "editor-widgets": ("Editor", []),
    }
    errors = violations(invalid, ["sandbox"])
    expected = "runtime target 'sandbox' links editor-only module 'editor-widgets'"
    if expected not in errors:
        raise RuntimeError("negative fixture did not diagnose the transitive runtime/editor link")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--graph", required=True, type=Path)
    parser.add_argument("--check-only", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    try:
        graph = parse_graph(args.graph)
        errors = violations(graph, ["fps_sandbox"])
        if errors:
            raise RuntimeError("\n".join(errors))
        if args.self_test:
            run_self_test()
    except (OSError, ValueError, RuntimeError) as error:
        print(error, file=sys.stderr)
        return 1
    print("Runtime target graph is editor-free; negative boundary fixture is rejected"
          if args.self_test else "Runtime target graph is editor-free")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
