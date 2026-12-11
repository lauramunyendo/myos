#!/usr/bin/env python3
"""End-to-end MyOS checks via QEMU monitor (Mode 13h framebuffer)."""

from __future__ import annotations

import re
import socket
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent
DISK = ROOT / "disk.img"
HOST, PORT = "127.0.0.1", 4444
FB_PATH = Path("/tmp/myos_e2e_fb.bin")

GFX_W, GFX_H = 320, 200
BODY_X, BODY_Y = 10, 42
FONT_W, FONT_H = 8, 8
COL_TEXT, COL_BODY, COL_TITLE, COL_ACCENT = 5, 4, 3, 6
COL_DESK, COL_BAR, COL_LIGHT, COL_OK = 1, 2, 8, 15
COL_BTN, COL_BTNON = 11, 12

FONT: dict[str, tuple[int, ...]] = {}


def load_font_from_header() -> None:
    hdr = (ROOT / "font8x8.h").read_text()
    glyphs: list[tuple[int, ...]] = []
    for block in re.findall(r"\{([^}]+)\}", hdr):
        nums = [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\d+", block)]
        if len(nums) == 8:
            glyphs.append(tuple(nums))
    if len(glyphs) < 95:
        raise SystemExit("font8x8.h parse failed")
    for i, g in enumerate(glyphs[:95]):  # 32..126 only (skip trailing blank)
        FONT[chr(32 + i)] = g


def dump_fb(mon) -> bytes:
    try:
        FB_PATH.unlink()
    except FileNotFoundError:
        pass
    # Quote path: unquoted '/' is parsed as division in QEMU monitor.
    mon(f'pmemsave 0xa0000 {GFX_W * GFX_H} "{FB_PATH}"', wait=0.2)
    for _ in range(40):
        if FB_PATH.exists() and FB_PATH.stat().st_size >= GFX_W * GFX_H:
            break
        time.sleep(0.05)
    if not FB_PATH.exists():
        raise RuntimeError("pmemsave did not create framebuffer dump")
    return FB_PATH.read_bytes()[: GFX_W * GFX_H]


def cell_bits_strict(fb: bytes, x: int, y: int, fg: set[int], bg: set[int]) -> tuple[int, ...] | None:
    bits: list[int] = []
    for row in range(FONT_H):
        byte = 0
        for col in range(FONT_W):
            px = fb[(y + row) * GFX_W + (x + col)]
            if px in fg:
                byte |= 1 << col
            elif px not in bg:
                return None
        bits.append(byte)
    return tuple(bits)


def decode_cell(fb: bytes, x: int, y: int, inv: dict) -> str:
    for fg, bg in (
        ({COL_TEXT, COL_ACCENT}, {COL_BODY, COL_TITLE}),
        ({COL_ACCENT}, {COL_TITLE}),
        ({COL_TEXT}, {COL_BODY}),
        ({COL_TEXT}, {COL_BAR}),
        ({COL_LIGHT}, {COL_DESK}),
        ({COL_ACCENT}, {COL_OK, COL_BAR, COL_BTN, COL_BTNON}),
        ({COL_TEXT}, {COL_BTN, COL_BTNON, COL_BAR}),
    ):
        b = cell_bits_strict(fb, x, y, fg, bg)
        if b is None:
            continue
        if b == (0,) * 8:
            return " "
        return inv.get(b, ".")
    return "."


def ocr_region(fb: bytes, x0: int, y0: int, cols: int, rows: int) -> str:
    inv = {v: k for k, v in FONT.items() if k != " "}
    inv[(0,) * 8] = " "
    lines: list[str] = []
    for r in range(rows):
        chars: list[str] = []
        for c in range(cols):
            chars.append(decode_cell(fb, x0 + c * FONT_W, y0 + r * FONT_H, inv))
        lines.append("".join(chars).rstrip())
    return "\n".join(lines)


def screen_text(fb: bytes) -> str:
    body = ocr_region(fb, BODY_X, BODY_Y, 37, 16)
    title = ocr_region(fb, 12, 20, 20, 1)
    bar = ocr_region(fb, 4, 3, 30, 1)
    task = ocr_region(fb, 6, 188, 30, 1)
    icons = ocr_region(fb, 12, 48, 12, 8)  # desktop icon labels area
    return "\n".join([bar, title, body, task, icons])


def main() -> int:
    load_font_from_header()
    if not DISK.exists():
        print("disk.img missing; run make first", file=sys.stderr)
        return 1

    img = DISK.read_bytes()
    assert img[510:512] == b"\x55\xaa", "MBR signature missing"
    assert img[512:516] == b"\x02\xb0\xad\x1b", "kernel Multiboot magic missing at LBA1"

    proc = subprocess.Popen(
        [
            "qemu-system-i386",
            "-drive",
            f"file={DISK},format=raw,index=0,media=disk",
            "-boot",
            "order=c,strict=on",
            "-net",
            "none",
            "-m",
            "64",
            "-display",
            "none",
            "-no-reboot",
            "-no-shutdown",
            "-monitor",
            f"tcp:{HOST}:{PORT},server,nowait",
        ],
        cwd=ROOT,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )

    fails: list[str] = []
    try:
        sock = None
        for _ in range(40):
            try:
                sock = socket.create_connection((HOST, PORT), timeout=1)
                break
            except OSError:
                time.sleep(0.1)
        if sock is None:
            print("FAIL: could not connect to QEMU monitor", file=sys.stderr)
            return 1

        time.sleep(0.3)
        try:
            sock.settimeout(0.3)
            sock.recv(4096)
        except OSError:
            pass

        def mon(cmd: str, wait: float = 0.05) -> str:
            sock.sendall((cmd + "\n").encode())
            time.sleep(wait)
            chunks: list[bytes] = []
            sock.settimeout(0.05)
            try:
                while True:
                    data = sock.recv(65536)
                    if not data:
                        break
                    chunks.append(data)
                    sock.settimeout(0.02)
            except OSError:
                pass
            return b"".join(chunks).decode("utf-8", "replace")

        def send_str(text: str) -> None:
            for ch in text:
                if ch == " ":
                    mon("sendkey spc", 0.02)
                elif ch == "\n":
                    mon("sendkey ret", 0.04)
                else:
                    mon("sendkey " + ch, 0.02)

        def check(name: str, cond: bool, detail: str = "") -> None:
            if cond:
                print(f"PASS {name}")
            else:
                fails.append(f"{name}: {detail}")
                print(f"FAIL {name}: {detail}")

        def grab() -> str:
            return screen_text(dump_fb(mon))

        time.sleep(1.0)
        regs = mon("info registers", 0.3)
        eip_m = re.search(r"EIP=([0-9a-fA-F]+)", regs)
        eip = int(eip_m.group(1), 16) if eip_m else 0
        check("kernel running", eip >= 0x100000, f"EIP={eip:#x}")

        fb = dump_fb(mon)
        check("mode13 framebuffer", len(fb) >= GFX_W * GFX_H, f"len={len(fb)}")
        desk_ok = any(fb[15 * GFX_W + i] == 1 for i in range(GFX_W))
        icon_ok = any(px == 13 for px in fb)  # COL_ICON
        bar_ok = any(fb[i] == COL_BAR for i in range(GFX_W * 14))  # top menu bar
        check(
            "mode13 colors",
            desk_ok and icon_ok and bar_ok,
            f"desk={desk_ok} icon={icon_ok} bar={bar_ok}",
        )

        text = grab()
        check(
            "boots to desktop",
            "MyOS" in text and ("Notes" in text or "Start" in text),
            repr(text[:240]),
        )

        mon("sendkey f1", 0.25)
        time.sleep(0.35)
        text = grab()
        check("notes welcome", "Welcome to MyOS" in text, repr(text[:200]))
        check(
            "notes needs scroll",
            "Line 30" not in text and "bottom of seed" not in text,
            repr(text),
        )

        for _ in range(6):
            mon("sendkey pgdn", 0.08)
        time.sleep(0.35)
        text = grab()
        check(
            "notes PgDn",
            "Line 30" in text or "bottom of seed" in text,
            repr(text),
        )

        for _ in range(8):
            mon("sendkey pgup", 0.08)
        time.sleep(0.35)
        text = grab()
        check("notes PgUp", "Welcome to MyOS" in text, repr(text[:200]))

        mon("sendkey f2", 0.25)
        time.sleep(0.3)
        send_str("clear\n")
        time.sleep(0.2)
        for i in range(25):
            send_str(f"echo line{i:02d}\n")
        time.sleep(0.4)
        text = grab()
        check("term bottom", "line24" in text, repr(text))

        for _ in range(5):
            mon("sendkey pgup", 0.08)
        time.sleep(0.35)
        text = grab()
        older = any(f"line{i:02d}" in text for i in range(0, 8))
        check("term PgUp", older, repr(text))

        for _ in range(8):
            mon("sendkey pgdn", 0.08)
        time.sleep(0.35)
        text = grab()
        check("term PgDn", "line24" in text, repr(text))

        send_str("echo lauralaura\n")
        time.sleep(0.3)
        text = grab()
        check("echo intact", "lauralaura" in text, repr(text))

        mon("sendkey f1", 0.25)
        time.sleep(0.3)
        text = grab()
        check(
            "switch Notes",
            "Welcome to MyOS" in text or "Notes" in text,
            repr(text[:240]),
        )

        mon("quit")
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=2)
        except subprocess.TimeoutExpired:
            proc.kill()
        try:
            FB_PATH.unlink()
        except FileNotFoundError:
            pass

    if fails:
        print("\nE2E FAILURES:")
        for f in fails:
            print(" -", f)
        return 1
    print("\nALL E2E TESTS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
