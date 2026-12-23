#!/usr/bin/env python3
"""Emit the immutable u32 topology for Liquid's native 32x32 render lattice."""
from pathlib import Path
import argparse
import struct

CELLS = 32
STRIDE = CELLS + 1
VERTICES = STRIDE * STRIDE
INDEX_COUNT = CELLS * CELLS * 6
ORDER = ((0, 0), (0, 1), (1, 0), (1, 0), (0, 1), (1, 1))


def indices():
    for row in range(CELLS):
        for column in range(CELLS):
            for dx, dy in ORDER:
                yield column + dx + (row + dy) * STRIDE


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?", default=Path(__file__).resolve().parent / "surface-indices.u32le")
    path = parser.parse_args().output
    values = tuple(indices())
    assert len(values) == INDEX_COUNT == 6144
    assert max(values) == VERTICES - 1 == 1088
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(struct.pack(f"<{INDEX_COUNT}I", *values))


if __name__ == "__main__":
    main()
