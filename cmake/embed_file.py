#!/usr/bin/env python3
"""Embed a file as a C23 byte array with its byte length."""

import argparse
from pathlib import Path
import re


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("symbol")
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", args.symbol):
        parser.error("symbol must be a C identifier")

    data = args.input.read_bytes()
    if args.input.suffix in (".vert", ".frag"):
        data = re.sub(
            rb'^#include "([A-Za-z0-9_]+\.glsl)"$',
            lambda match: args.input.with_name(match[1].decode("ascii")).read_bytes(),
            data,
            flags=re.MULTILINE,
        )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", encoding="ascii", newline="\n") as header:
        header.write("#pragma once\n\n#include <stddef.h>\n#include <stdint.h>\n\n")
        header.write(f"static const uint8_t {args.symbol}[] = {{\n")
        # Give an empty input one storage byte with a logical length of zero.
        storage = data or b"\0"
        for offset in range(0, len(storage), 12):
            row = ", ".join(f"0x{byte:02x}" for byte in storage[offset : offset + 12])
            header.write(f"    {row},\n")
        header.write(f"}};\nstatic const size_t {args.symbol}_len = {len(data)};\n")


if __name__ == "__main__":
    main()
