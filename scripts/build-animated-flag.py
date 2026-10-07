"""Regenerate the original, low-poly skeletal waving-flag starter mesh."""

from __future__ import annotations

import math
import pathlib
import struct
import sys


def u32(value: int) -> bytes:
    return struct.pack("<I", value)


def f32(value: float) -> bytes:
    return struct.pack("<f", value)


def main() -> int:
    output = pathlib.Path(sys.argv[1]) if len(sys.argv) == 2 else pathlib.Path(
        "projects/fps-sandbox/assets/gameobjects/animated-flag.fpsmesh"
    )
    triangles: list[tuple[tuple[float, float, float], ...]] = []

    # Four-sided, deliberately faceted pole.
    corners = [(-0.48, -0.5, -0.025), (-0.44, -0.5, -0.025),
               (-0.44, -0.5, 0.025), (-0.48, -0.5, 0.025),
               (-0.48, 0.5, -0.025), (-0.44, 0.5, -0.025),
               (-0.44, 0.5, 0.025), (-0.48, 0.5, 0.025)]
    for a, b, c, d in ((0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
        triangles.extend(((corners[a], corners[b], corners[c]),
                          (corners[a], corners[c], corners[d])))

    columns = 4
    rows = 5
    grid: list[list[tuple[float, float, float]]] = []
    for row in range(rows):
        y = -0.30 + 0.80 * row / (rows - 1)
        grid.append([(-0.40 + 0.90 * column / (columns - 1), y, 0.0)
                     for column in range(columns)])
    for row in range(rows - 1):
        for column in range(columns - 1):
            a, b = grid[row][column], grid[row][column + 1]
            c, d = grid[row + 1][column + 1], grid[row + 1][column]
            triangles.extend(((a, b, c), (a, c, d)))

    vertices: list[tuple[float, ...]] = []
    influences: list[tuple[tuple[int, int, int, int], tuple[float, float, float, float]]] = []
    indices: list[int] = []

    def append_triangle(triangle: tuple[tuple[float, float, float], ...]) -> None:
        p0, p1, p2 = triangle
        u = tuple(p1[i] - p0[i] for i in range(3))
        v = tuple(p2[i] - p0[i] for i in range(3))
        normal = (u[1] * v[2] - u[2] * v[1],
                  u[2] * v[0] - u[0] * v[2],
                  u[0] * v[1] - u[1] * v[0])
        length = math.sqrt(sum(component * component for component in normal))
        normal = tuple(component / length for component in normal)
        for point in triangle:
            x, y, z = point
            vertices.append((x, y, z, *normal, (x + 0.5), y + 0.5))
            if x < -0.41:  # Pole remains rigid on the root joint.
                influences.append(((0, 0, 0, 0), (1.0, 0.0, 0.0, 0.0)))
            elif y < -0.10:
                influences.append(((0, 0, 0, 0), (1.0, 0.0, 0.0, 0.0)))
            elif y < 0.10:
                blend = (y + 0.10) / 0.20
                influences.append(((0, 1, 0, 0), (1 - blend, blend, 0.0, 0.0)))
            elif y < 0.30:
                blend = (y - 0.10) / 0.20
                influences.append(((1, 2, 0, 0), (1 - blend, blend, 0.0, 0.0)))
            else:
                influences.append(((2, 0, 0, 0), (1.0, 0.0, 0.0, 0.0)))
            indices.append(len(vertices) - 1)

    for triangle in triangles:
        append_triangle(triangle)

    result = bytearray(b"FPSMESH2")
    result += u32(len(vertices)) + u32(len(indices))
    result += b"".join(f32(value) for value in (0.98, 1.0, 0.05))
    for vertex in vertices:
        result += b"".join(f32(value) for value in vertex)
    for index in indices:
        result += u32(index)
    result += b"".join(f32(value) for value in (
        1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1
    ))  # Mesh-node inverse bind transform.

    def joint(name: str, parent: int, translation: tuple[float, float, float],
              inverse_y: float) -> bytes:
        record = bytearray()
        encoded_name = name.encode("utf-8")
        record += u32(len(encoded_name)) + encoded_name + u32(parent + 1)
        record += b"".join(f32(value) for value in translation)
        record += b"".join(f32(value) for value in (0, 0, 0, 1))
        record += b"".join(f32(value) for value in (1, 1, 1))
        record += b"".join(f32(value) for value in (
            1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, inverse_y, 0, 1
        ))
        return bytes(record)

    result += u32(3)
    result += joint("pole-root", -1, (0, -0.30, 0), 0.30)
    result += joint("banner-mid", 0, (0, 0.40, 0), -0.10)
    result += joint("banner-tip", 1, (0, 0.40, 0), -0.50)
    result += u32(len(influences))
    for joints, weights in influences:
        result += b"".join(u32(value) for value in joints)
        result += b"".join(f32(value) for value in weights)

    result += u32(1)
    clip_name = b"wave"
    result += u32(len(clip_name)) + clip_name + f32(2.0) + u32(2)
    for joint_index, angles in ((1, (0.0, 0.32, 0.0)), (2, (0.0, -0.48, 0.0))):
        result += u32(joint_index) + u32(1) + u32(0) + u32(3)
        for time, angle in zip((0.0, 1.0, 2.0), angles):
            result += f32(time)
            result += b"".join(f32(value) for value in
                               (0.0, 0.0, math.sin(angle / 2), math.cos(angle / 2)))

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(result)
    print(f"Wrote {output} ({len(vertices)} vertices, 3 joints, 1 clip)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
