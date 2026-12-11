#!/usr/bin/env python3
"""Pack stage1 MBR + flat kernel into a bootable raw disk image."""

from __future__ import annotations

import struct
import sys
from pathlib import Path

MAX_KERNEL_SECTORS = 200  # keep under low-memory load buffer (0x8000 → <0xA0000)


def main() -> int:
    if len(sys.argv) != 4:
        print(f"usage: {sys.argv[0]} stage1.bin kernel.bin disk.img", file=sys.stderr)
        return 1

    stage1_path = Path(sys.argv[1])
    kernel_path = Path(sys.argv[2])
    out = Path(sys.argv[3])

    stage1 = stage1_path.read_bytes()
    kernel = kernel_path.read_bytes()

    if len(stage1) != 512:
        print(f"stage1 must be 512 bytes, got {len(stage1)}", file=sys.stderr)
        return 1
    if stage1[510:512] != b"\x55\xaa":
        print("stage1 missing 0xAA55 signature", file=sys.stderr)
        return 1

    kern_pad = (len(kernel) + 511) & ~511
    sectors = kern_pad // 512
    if sectors == 0 or sectors > MAX_KERNEL_SECTORS:
        print(
            f"kernel sectors {sectors} out of range 1..{MAX_KERNEL_SECTORS}",
            file=sys.stderr,
        )
        return 1

    # Multiboot magic should sit at the start of the flat image.
    if len(kernel) >= 4:
        magic = struct.unpack_from("<I", kernel, 0)[0]
        if magic != 0x1BADB002:
            print(
                f"warning: kernel.bin does not start with Multiboot magic "
                f"(got 0x{magic:08x})",
                file=sys.stderr,
            )

    disk_size = max(2 * 1024 * 1024, 512 + kern_pad)
    img = bytearray(disk_size)
    img[0:512] = stage1
    img[512 : 512 + len(kernel)] = kernel
    out.write_bytes(img)

    print(f"wrote {out} ({disk_size} bytes, kernel {sectors} sectors)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
