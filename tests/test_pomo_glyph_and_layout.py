#!/usr/bin/env python3
"""Verify per-font glyph coverage and measured pixel-width budgets for Pomodoro UI."""

from __future__ import annotations

import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import check_glyphs  # noqa: E402

FONT_14 = ROOT / "assets" / "fonts" / "pomo_font_cjk_14.c"
FONT_18 = ROOT / "assets" / "fonts" / "pomo_font_cjk_18.c"
FONT_48 = ROOT / "assets" / "fonts" / "pomo_font_digits_48.c"

ADV_RE = re.compile(r"\.adv_w\s*=\s*(\d+)")
LINE_HEIGHT_RE = re.compile(r"\.line_height\s*=\s*(\d+)")
GLYPH_BLOCK_RE = re.compile(r"static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc\[\]\s*=\s*\{(.*?)\};", re.S)
QUOTE_ARRAY_RE = re.compile(r"static const char \*const k_quotes\[POMO_QUOTE_COUNT\]\s*=\s*\{(.*?)\};", re.S)
STRING_RE = re.compile(r'"((?:[^"\\]|\\.)*)"')


def parse_font_metrics(path: Path) -> tuple[set[int], dict[int, int], int]:
    text = path.read_text(encoding="utf-8")
    cps = check_glyphs.font_codepoints(text, path.name)
    assert cps is not None, f"Failed to parse cmap from {path}"

    lh_match = LINE_HEIGHT_RE.search(text)
    assert lh_match is not None, f"Missing .line_height in {path}"
    line_height = int(lh_match.group(1))

    block_match = GLYPH_BLOCK_RE.search(text)
    assert block_match is not None, f"Missing glyph_dsc[] in {path}"
    adv_values = [int(m.group(1)) for m in ADV_RE.finditer(block_match.group(1))]
    sorted_cps = sorted(cps)
    assert len(adv_values) == len(sorted_cps) + 1, (
        f"{path.name}: expected {len(sorted_cps) + 1} glyph entries, found {len(adv_values)}"
    )
    adv_map = {cp: adv_values[idx + 1] for idx, cp in enumerate(sorted_cps)}
    return cps, adv_map, line_height


def measure_ceil_px(text: str, adv_map: dict[int, int]) -> int:
    total_q4 = 0
    for ch in text:
        cp = ord(ch)
        assert cp in adv_map, f"Missing glyph U+{cp:04X} ({ch!r}) while measuring {text!r}"
        total_q4 += adv_map[cp]
    return math.ceil(total_q4 / 16.0)


def kinsoku_wrap(text: str, max_cols: int = 12) -> list[str]:
    close_p = set("，。！？、：；”）")
    open_p = set("“（")
    lines: list[str] = []
    cur: list[str] = []
    n = len(text)
    for i, ch in enumerate(text):
        need_break = False
        if cur:
            if ch in open_p:
                ct = 0
                j = i + 2
                while j < n and text[j] in close_p:
                    ct += 1
                    j += 1
                grp = 2 + ct
                if len(cur) + 2 > max_cols or (grp <= max_cols and len(cur) + grp > max_cols):
                    need_break = True
            elif ch not in close_p:
                ct = 0
                j = i + 1
                while j < n and text[j] in close_p:
                    ct += 1
                    j += 1
                if len(cur) + 1 + ct > max_cols:
                    need_break = True
            elif len(cur) >= max_cols:
                need_break = True
        if need_break:
            lines.append("".join(cur))
            cur = []
        cur.append(ch)
    if cur:
        lines.append("".join(cur))
    return lines


def main() -> int:
    cps14, adv14, lh14 = parse_font_metrics(FONT_14)
    cps18, adv18, lh18 = parse_font_metrics(FONT_18)
    cps48, adv48, lh48 = parse_font_metrics(FONT_48)

    # 1. Negative test: rare kanji U+9F98 must NOT be present.
    assert 0x9F98 not in cps14 and 0x9F98 not in cps18, "Negative glyph U+9F98 unexpectedly present"

    # 2. Per-font coverage: EVERY non-ASCII display character in main/ must exist in BOTH CJK fonts.
    main_non_ascii: set[int] = set()
    for path in sorted((ROOT / "main").rglob("*")):
        if path.is_file() and path.suffix in {".c", ".h"}:
            text = path.read_text(encoding="utf-8")
            for lit in check_glyphs.scan_source(text):
                for cp in lit.codepoints:
                    if cp >= 0x80:
                        main_non_ascii.add(cp)

    missing14 = sorted(main_non_ascii - cps14)
    missing18 = sorted(main_non_ascii - cps18)
    assert not missing14, f"pomo_font_cjk_14 missing: {[f'U+{c:04X}' for c in missing14]}"
    assert not missing18, f"pomo_font_cjk_18 missing: {[f'U+{c:04X}' for c in missing18]}"

    # 3. Timer digits font covers 0-9 and ':'.
    for ch in "0123456789:":
        assert ord(ch) in cps48, f"pomo_font_digits_48 missing {ch!r}"

    # 4. Measure ALL 18 quotes wrapped lines against 176px x 102px inner quote body!
    qsrc = (ROOT / "main" / "pomo_quotes.c").read_text(encoding="utf-8")
    qm = QUOTE_ARRAY_RE.search(qsrc)
    assert qm is not None
    quotes = [m.group(1) for m in STRING_RE.finditer(qm.group(1))]
    assert len(quotes) == 18, f"Expected 18 quotes, got {len(quotes)}"
    for idx, q in enumerate(quotes, 1):
        lines = kinsoku_wrap(q, 12)
        assert 1 <= len(lines) <= 6, f"Quote {idx} wrapped to {len(lines)} lines (>6)"
        for line in lines:
            w = measure_ceil_px(line, adv14)
            assert w <= 176, f"Quote {idx} line {line!r} width {w}px > 176px"
    assert 6 * lh14 <= 102, f"6 * lh14 ({6 * lh14}) > 102px quote body height"

    # 5. Timer digits, phase badges, battery, tabs, hints, settings, buttons.
    for sample in ("99:59", "45:00", "25:00", "08:08", "00:00"):
        assert measure_ceil_px(sample, adv48) <= 148

    for phase in (
        "专注待机", "专注中", "专注暂停", "专注完成", "短休息中",
        "长休息中", "休息暂停", "休息结束", "确认放弃", "专注统计",
        "专注设置", "日期设置",
    ):
        assert measure_ceil_px(phase, adv14) <= 93, f"Phase {phase!r} too wide"

    for batt in ("100%", "99%", "86%", "0%", "--"):
        assert measure_ceil_px(batt, adv14) <= 42

    for tab in ("日", "周", "月", "导出"):
        assert measure_ceil_px(tab, adv14) <= 41, f"Tab {tab!r} too wide for 47px pill"

    for hint in (
        "上下选 · 确定开始 · 长按设置",
        "上下换语录 · 暂停 · 长按放弃",
        "上下换语录 · 继续 · 长按放弃",
        "上下换语录 · 暂停 · 长按跳过",
        "上下换语录 · 继续 · 长按跳过",
        "上下切换 · 确定执行",
        "上下选 · 摇一摇继续",
        "上下切页 · 导出 · 长按返回",
        "扫码得摘要 · 长按返回",
        "上下选 · 确定切换 · 长按返回",
        "上下改值 · 下一项 · 长按保存",
    ):
        w = measure_ceil_px(hint, adv14)
        assert w <= 208, f"Hint {hint!r} width {w}px > 208px"

    for name in (
        "专注时长", "短休时长", "长休时长", "语录展示", "当前日期",
        "屏幕亮度", "自动息屏", "提示音量", "自动连播", "体感手势",
        "重置统计", "返回计时",
    ):
        assert measure_ceil_px(name, adv14) <= 72, f"Setting {name!r} too wide"

    for val in (
        "60 分钟", "1分轮换", "3分轮换", "手动切换", "关闭",
        "2026-12-23", "低 30%", "中 65%", "高 90%", "30 秒",
        "1 分钟", "3 分钟", "常亮", "静音", "中 70%",
        "开", "关", "未检测到", "点击重置", "再按确认", "确定",
    ):
        assert measure_ceil_px(val, adv14) <= 96, f"Setting value {val!r} too wide"

    assert measure_ceil_px("确定：USB 导出 CSV/JSON", adv14) <= 188
    assert measure_ceil_px("毛主席语录", adv14) <= 110
    assert measure_ceil_px("18/18", adv14) <= 56
    assert measure_ceil_px("2026-12-23 · 星期三", adv14) <= 200
    assert measure_ceil_px("本周 12/21 - 12/27", adv14) <= 200
    assert measure_ceil_px("保存并返回", adv14) <= 140
    for title in ("放弃本次专注？", "专注完成！", "休息结束！", "2026-12-23"):
        assert measure_ceil_px(title, adv18) <= 180

    assert lh14 <= 22 and lh18 <= 30 and lh48 <= 52

    print(
        f"test_pomo_glyph_and_layout: PASS "
        f"(cjk_chars={len(main_non_ascii)}, quotes=18, lh14={lh14}, lh18={lh18}, lh48={lh48})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
