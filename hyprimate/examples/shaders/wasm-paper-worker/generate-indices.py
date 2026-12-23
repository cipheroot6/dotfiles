#!/usr/bin/env python3
"""Emit PaperInteraction's immutable top-first 24x24 cell topology as LE u32 indices."""
from pathlib import Path
import argparse
import struct

CELLS = 24
SIDE = CELLS + 1
INDEX_COUNT = CELLS * CELLS * 6


def indices():
    for row in range(CELLS):
        for column in range(CELLS):
            a = row * SIDE + column
            b = a + 1
            c = a + SIDE
            d = c + 1
            yield from (a, b, d, a, d, c)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    output = parser.parse_args().output
    values = tuple(indices())
    assert len(values) == INDEX_COUNT == 3456
    assert max(values) == SIDE * SIDE - 1 == 624
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(struct.pack(f"<{INDEX_COUNT}I", *values))


if __name__ == "__main__":
    main()
