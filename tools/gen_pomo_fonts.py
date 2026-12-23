#!/usr/bin/env python3
"""Extract Noto Sans CJK SC from system TTC and generate LVGL 9.5 subset fonts."""

from __future__ import annotations

import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GLYPHS_FILE = ROOT / "assets" / "fonts" / "pomo_glyphs.txt"
OUT_DIR = ROOT / "assets" / "fonts"
CHECK_GLYPHS_DIR = ROOT / "tools"

sys.path.insert(0, str(CHECK_GLYPHS_DIR))
import check_glyphs  # noqa: E402

TTC_REGULAR = Path("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc")
TTC_BOLD = Path("/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc")
SC_FACE_INDEX = 2  # Verified via fc-query: index 2 = Noto Sans CJK SC

EXTRA_SYMBOLS = "：，。、？！·（）—…×％"


def extract_ttc_face(ttc_path: Path, face_index: int, out_otf: Path) -> None:
    """Pure-Python TTC -> standalone SFNT (.otf/.ttf) extractor."""
    data = ttc_path.read_bytes()
    if data[:4] != b"ttcf":
        raise ValueError(f"{ttc_path}: not a TTC file")
    _major, _minor, num_fonts = struct.unpack_from(">HHI", data, 4)
    if face_index >= num_fonts:
        raise ValueError(f"{ttc_path}: face_index {face_index} >= {num_fonts}")

    font_offset = struct.unpack_from(">I", data, 12 + face_index * 4)[0]
    sfnt_ver, num_tables, search_range, entry_sel, range_shift = struct.unpack_from(
        ">IHHHH", data, font_offset
    )

    records = []
    pos = font_offset + 12
    for _ in range(num_tables):
        tag, checksum, offset, length = struct.unpack_from(">4sIII", data, pos)
        records.append((tag, checksum, offset, length))
        pos += 16

    header = bytearray(struct.pack(">IHHHH", sfnt_ver, num_tables, search_range, entry_sel, range_shift))
    body = bytearray()
    cur_offset = 12 + num_tables * 16

    for tag, checksum, offset, length in records:
        table_data = data[offset : offset + length]
        if tag == b"name":
            if b"SC" not in table_data and "SC".encode("utf-16-be") not in table_data:
                raise ValueError(f"{ttc_path} face {face_index}: name table does not mention SC")
        pad = (4 - (length % 4)) % 4
        header += struct.pack(">4sIII", tag, checksum, cur_offset, length)
        body += table_data + (b"\x00" * pad)
        cur_offset += length + pad

    out_otf.write_bytes(bytes(header + body))


def collect_glyph_inventory() -> str:
    chars: set[str] = set()
    # Full printable ASCII 0x20..0x7E
    for cp in range(0x20, 0x7F):
        chars.add(chr(cp))
    # Required CJK punctuation
    for ch in EXTRA_SYMBOLS:
        chars.add(ch)
    # Every non-ASCII display character from main/
    main_dir = ROOT / "main"
    for path in sorted(main_dir.rglob("*")):
        if path.is_file() and path.suffix in {".c", ".h"}:
            text = path.read_text(encoding="utf-8")
            for lit in check_glyphs.scan_source(text):
                for cp in lit.codepoints:
                    if cp >= 0x20:
                        chars.add(chr(cp))
    # Deterministic sorted order
    return "".join(sorted(chars, key=ord))


def run_lv_font_conv(
    font_path: Path,
    out_path: Path,
    font_name: str,
    size: int,
    symbols: str,
    extra_args: list[str] | None = None,
) -> None:
    cmd = [
        "npx",
        "--yes",
        "lv_font_conv@1.5.3",
        "--font",
        str(font_path),
        "--size",
        str(size),
        "--bpp",
        "4",
        "--format",
        "lvgl",
        "--no-compress",
        "--lv-font-name",
        font_name,
        "--lv-include",
        "lvgl.h",
        "--symbols",
        symbols,
        "--output",
        str(out_path),
    ]
    if extra_args:
        cmd.extend(extra_args)
    subprocess.run(cmd, check=True)


def verify_face_family(otf_path: Path) -> str:
    out = subprocess.check_output(
        ["fc-query", "-f", "%{family}\n", str(otf_path)], text=True
    ).strip()
    if "SC" not in out:
        raise ValueError(f"Expected Noto Sans CJK SC, got: {out}")
    return out


def main() -> int:
    if not TTC_REGULAR.is_file() or not TTC_BOLD.is_file():
        print("ERROR: NotoSansCJK TTC fonts not found", file=sys.stderr)
        return 1
    if not shutil.which("npx"):
        print("ERROR: npx not available", file=sys.stderr)
        return 1

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    inventory = collect_glyph_inventory()
    GLYPHS_FILE.write_text(inventory + "\n", encoding="utf-8")
    non_ascii = [ch for ch in inventory if ord(ch) >= 0x80]
    print(f"Collected {len(inventory)} total chars ({len(non_ascii)} non-ASCII) -> {GLYPHS_FILE}")

    with tempfile.TemporaryDirectory(prefix="pomo-fonts-") as tmp:
        reg_otf = Path(tmp) / "NotoSansCJKsc-Regular.otf"
        bold_otf = Path(tmp) / "NotoSansCJKsc-Bold.otf"
        extract_ttc_face(TTC_REGULAR, SC_FACE_INDEX, reg_otf)
        extract_ttc_face(TTC_BOLD, SC_FACE_INDEX, bold_otf)
        print("Verified Regular face:", verify_face_family(reg_otf))
        print("Verified Bold face:   ", verify_face_family(bold_otf))

        run_lv_font_conv(
            reg_otf, OUT_DIR / "pomo_font_cjk_14.c", "pomo_font_cjk_14", 14, inventory
        )
        run_lv_font_conv(
            bold_otf, OUT_DIR / "pomo_font_cjk_18.c", "pomo_font_cjk_18", 18, inventory
        )
        run_lv_font_conv(
            bold_otf, OUT_DIR / "pomo_font_digits_48.c", "pomo_font_digits_48", 48, "0123456789:"
        )

    for name in ("pomo_font_cjk_14.c", "pomo_font_cjk_18.c", "pomo_font_digits_48.c"):
        p = OUT_DIR / name
        print(f"Generated {p.relative_to(ROOT)} ({p.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
