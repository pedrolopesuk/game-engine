"""Convert a material-coloured Wavefront OBJ (e.g. the CC0 Quaternius gun pack) to a GLB the
engine importer accepts, plus a palette PNG holding the material colours.

The engine draws one texture per entity, so each OBJ material becomes a small block of a palette
texture and every face samples the centre of its material's block. MTL Kd colours are linear
(Blender export) and are written to the PNG as sRGB.

Usage:
  python scripts/convert-obj-to-glb.py <in.obj> <out.glb> <out-palette.png>
      [--length METRES] [--forward +x|-x|+z|-z]

--length rescales so the model's extent along its forward axis equals METRES.
--forward names the source axis the barrel points along; output always points down +Z, +Y up.
"""

import argparse
import json
import math
import pathlib
import struct
import zlib

BLOCK = 4  # palette pixels per material (square), so filtering never bleeds between colours


def read_mtl(path):
    colours, name = {}, None
    for line in path.read_text(encoding="utf-8").splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "newmtl":
            name = " ".join(parts[1:])
            colours[name] = (0.8, 0.8, 0.8)
        elif parts[0] == "Kd" and name is not None:
            colours[name] = tuple(float(v) for v in parts[1:4])
    return colours


def srgb(linear):
    linear = min(max(linear, 0.0), 1.0)
    value = 12.92 * linear if linear <= 0.0031308 else 1.055 * linear ** (1 / 2.4) - 0.055
    return int(round(value * 255))


def write_png(path, width, height, rgba_rows):
    raw = b"".join(b"\x00" + row for row in rgba_rows)

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))

    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
                     chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def orient(forward):
    # Returns a function mapping a source vector so `forward` becomes +Z (rotation about Y).
    if forward == "+z":
        return lambda v: (v[0], v[1], v[2])
    if forward == "-z":
        return lambda v: (-v[0], v[1], -v[2])
    if forward == "+x":
        return lambda v: (-v[2], v[1], v[0])
    if forward == "-x":
        return lambda v: (v[2], v[1], -v[0])
    raise ValueError("forward must be one of +x, -x, +z, -z")


def convert(obj_path, glb_path, png_path, length, forward, brightness=1.0):
    obj_path = pathlib.Path(obj_path)
    positions, normals, faces = [], [], []
    materials, material = {}, None
    mtl = {}
    for line in obj_path.read_text(encoding="utf-8").splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "mtllib":
            mtl = read_mtl(obj_path.parent / " ".join(parts[1:]))
        elif parts[0] == "v":
            positions.append(tuple(float(v) for v in parts[1:4]))
        elif parts[0] == "vn":
            normals.append(tuple(float(v) for v in parts[1:4]))
        elif parts[0] == "usemtl":
            material = " ".join(parts[1:])
            materials.setdefault(material, len(materials))
        elif parts[0] == "f":
            corners = []
            for token in parts[1:]:
                fields = token.split("/")
                vertex = int(fields[0])
                normal = int(fields[2]) if len(fields) > 2 and fields[2] else 0
                corners.append((vertex - 1 if vertex > 0 else len(positions) + vertex,
                                normal - 1 if normal > 0 else (len(normals) + normal if normal else -1)))
            if material is None:
                material = "default"
                materials.setdefault(material, 0)
            for i in range(1, len(corners) - 1):  # fan triangulation
                faces.append((materials[material], corners[0], corners[i], corners[i + 1]))
    if not faces:
        raise SystemExit("no faces in " + str(obj_path))

    rotate = orient(forward)
    rotated = [rotate(p) for p in positions]
    zs = [p[2] for p in rotated]
    scale = length / (max(zs) - min(zs)) if length else 1.0
    centre = [(min(p[i] for p in rotated) + max(p[i] for p in rotated)) / 2 for i in range(3)]

    count = len(materials)
    width = BLOCK * count
    out_positions, out_normals, out_uvs = [], [], []
    for index, a, b, c in faces:
        u = (index * BLOCK + BLOCK / 2) / width
        corners = (a, b, c)
        for vertex, normal in corners:
            p = rotated[vertex]
            out_positions.append(tuple((p[i] - centre[i]) * scale for i in range(3)))
            if normal >= 0:
                n = rotate(normals[normal])
            else:
                pa, pb, pc = (rotated[k[0]] for k in corners)
                e1 = [pb[i] - pa[i] for i in range(3)]
                e2 = [pc[i] - pa[i] for i in range(3)]
                n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                     e1[0] * e2[1] - e1[1] * e2[0])
            magnitude = math.sqrt(sum(v * v for v in n)) or 1.0
            out_normals.append(tuple(v / magnitude for v in n))
            out_uvs.append((u, 0.5))

    # Palette PNG: one BLOCK x BLOCK square per material, in first-use order.
    ordered = sorted(materials.items(), key=lambda item: item[1])
    def colour(name):
        return [srgb(channel * brightness) for channel in mtl.get(name, (0.8, 0.8, 0.8))]

    row = b"".join(bytes((*colour(name), 255)) * BLOCK for name, _ in ordered)
    write_png(pathlib.Path(png_path), width, BLOCK, [row] * BLOCK)

    def pack(values, fmt):
        return b"".join(struct.pack(fmt, *v) for v in values)

    vertex_count = len(out_positions)
    indices = list(range(vertex_count))
    index_format = "<I"
    blobs = [pack(out_positions, "<3f"), pack(out_normals, "<3f"), pack(out_uvs, "<2f"),
             b"".join(struct.pack(index_format, i) for i in indices)]
    views, offset = [], 0
    for i, blob in enumerate(blobs):
        views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(blob),
                      "target": 34963 if i == 3 else 34962})
        offset += len(blob)
        offset += (-offset) % 4
    binary = b""
    for blob in blobs:
        binary += blob + b"\x00" * ((-len(blob)) % 4)
    mins = [min(p[i] for p in out_positions) for i in range(3)]
    maxs = [max(p[i] for p in out_positions) for i in range(3)]
    document = {
        "asset": {"version": "2.0", "generator": "fps-engine convert-obj-to-glb.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": obj_path.stem}],
        "meshes": [{"name": obj_path.stem, "primitives": [{
            "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3}]}],
        "buffers": [{"byteLength": len(binary)}],
        "bufferViews": views,
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": vertex_count, "type": "VEC3",
             "min": mins, "max": maxs},
            {"bufferView": 1, "componentType": 5126, "count": vertex_count, "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": vertex_count, "type": "VEC2"},
            {"bufferView": 3, "componentType": 5125, "count": len(indices), "type": "SCALAR"},
        ],
    }
    json_bytes = json.dumps(document, separators=(",", ":")).encode("utf-8")
    json_bytes += b" " * ((-len(json_bytes)) % 4)
    total = 12 + 8 + len(json_bytes) + 8 + len(binary)
    glb = (struct.pack("<III", 0x46546C67, 2, total) +
           struct.pack("<II", len(json_bytes), 0x4E4F534A) + json_bytes +
           struct.pack("<II", len(binary), 0x004E4942) + binary)
    pathlib.Path(glb_path).write_bytes(glb)
    size = [round((maxs[i] - mins[i]), 3) for i in range(3)]
    print(f"{glb_path}: {vertex_count} vertices, {len(materials)} materials, size {size} m")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("obj")
    parser.add_argument("glb")
    parser.add_argument("palette")
    parser.add_argument("--length", type=float, default=0.0)
    parser.add_argument("--forward", default="+z")
    parser.add_argument("--brightness", type=float, default=1.0,
                        help="linear multiplier on MTL Kd colours before sRGB encoding")
    args = parser.parse_args()
    convert(args.obj, args.glb, args.palette, args.length, args.forward, args.brightness)


if __name__ == "__main__":
    main()
