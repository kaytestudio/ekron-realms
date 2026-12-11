#!/usr/bin/env python3
"""Checks that a screenshot (the uncompressed 24-bit TGA of Ekron's
"screenshot" command) shows a drawn frame: the expected size when given,
and more than a handful of colours. Prints its size, colour count and
mean colour. Used by CI after rendering a frame on Mesa's llvmpipe.

    check_screenshot.py shot.tga [--size WxH] [--min-colors N]
"""
import argparse
import struct
import sys


def read_tga(path):
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 18:
        raise ValueError("too short for a TGA header")
    id_len, cmap_type, image_type = data[0], data[1], data[2]
    width, height = struct.unpack_from("<HH", data, 12)
    bpp = data[16]
    if cmap_type != 0 or image_type != 2 or bpp != 24:
        raise ValueError(f"not an uncompressed 24-bit TGA (type {image_type}, {bpp} bpp)")
    start = 18 + id_len
    pixels = data[start:start + width * height * 3]
    if len(pixels) != width * height * 3:
        raise ValueError("pixel data is cut short")
    return width, height, pixels


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("path")
    parser.add_argument("--size", help="expected WxH")
    parser.add_argument("--min-colors", type=int, default=64)
    args = parser.parse_args()
    try:
        width, height, pixels = read_tga(args.path)
    except (OSError, ValueError) as e:
        print(f"{args.path}: {e}", file=sys.stderr)
        return 1
    colors = set()
    sums = [0, 0, 0]
    for i in range(0, len(pixels), 3):
        b, g, r = pixels[i], pixels[i + 1], pixels[i + 2]
        colors.add((r, g, b))
        sums[0] += r
        sums[1] += g
        sums[2] += b
    n = max(width * height, 1)
    mean = tuple(round(s / n) for s in sums)
    print(f"{args.path}: {width}x{height}, {len(colors)} colours, mean RGB {mean}")
    if args.size and f"{width}x{height}" != args.size:
        print(f"{args.path}: expected {args.size}", file=sys.stderr)
        return 1
    if len(colors) < args.min_colors:
        print(f"{args.path}: only {len(colors)} colours, nothing was drawn", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
