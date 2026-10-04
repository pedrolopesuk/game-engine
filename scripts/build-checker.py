"""Build the original sandbox checker source into an uncompressed 24-bit BMP.

No downloads or third-party art; output is a deterministic build artifact.
"""

import json
import pathlib
import struct
import sys


def build(source, output):
    settings = json.loads(source.read_text(encoding="utf-8"))
    if settings.get("version") != 1:
        raise ValueError("unsupported checker source version; expected 1")
    width, height, cell = (settings[key] for key in ("width", "height", "cell"))
    if not all(type(value) is int and 1 <= value <= 2048 for value in (width, height, cell)):
        raise ValueError("checker dimensions/cell must be integers in 1..2048")
    colors = settings["colors"]
    if (len(colors) != 2 or any(len(color) != 3 for color in colors) or
            any(type(value) is not int or not 0 <= value <= 255
                for color in colors for value in color)):
        raise ValueError("checker colors must be two RGB byte triples")
    rows = bytearray()
    padding = bytes((-width * 3) % 4)
    # BMP stores bottom-up BGR rows; the source pattern uses top-down RGB coordinates.
    for y in reversed(range(height)):
        for x in range(width):
            rows.extend(reversed(colors[((x // cell) + (y // cell)) % 2]))
        rows.extend(padding)
    header = struct.pack("<2sIHHI", b"BM", 54 + len(rows), 0, 0, 54)
    header += struct.pack("<IiiHHIIiiII", 40, width, height, 1, 24, 0, len(rows), 0, 0, 0, 0)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(header + rows)


if __name__ == "__main__":
    build(pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]))
