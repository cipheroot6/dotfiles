#!/usr/bin/env python3
"""Generate the native 64x64 chart's immutable little-endian index assets."""
from pathlib import Path
import struct

CELLS = 64
STRIDE = CELLS + 1
VERTICES_PER_SIDE = STRIDE * STRIDE
DIRECTORY = Path(__file__).resolve().parent


def indices(side):
    offset = side * VERTICES_PER_SIDE
    for row in range(CELLS):
        for column in range(CELLS):
            first = offset + row * STRIDE + column
            next_row = first + STRIDE
            if side == 0:
                yield from (first, next_row, first + 1, first + 1, next_row, next_row + 1)
            else:
                yield from (first, first + 1, next_row, first + 1, next_row + 1, next_row)


def main():
    front = tuple(indices(0))
    back = tuple(indices(1))
    for name, values in (("worlds-indices.u32le", front + back),
                         ("foreground-indices.u32le", front)):
        (DIRECTORY / name).write_bytes(struct.pack(f"<{len(values)}I", *values))
        print(f"{name}: {len(values)} indices, {len(values) * 4} bytes")


if __name__ == "__main__":
    main()
