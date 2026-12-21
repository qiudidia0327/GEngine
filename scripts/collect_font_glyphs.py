#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
collect_font_glyphs.py
======================

Scan the engine's editable text sources (C/C++ source, i18n JSON, templates,
Lua scripts and markdown) and emit a C++ header containing the sorted set of
Unicode codepoints that may be rendered by the editor UI.

The editor font atlas only contains glyphs that were explicitly requested.
Previously the glyph set was built from the 2500-character ImGui common Chinese
table, the i18n JSON files and a small hard-coded label list. New / hard-coded
Chinese strings (or template metadata) that used a character outside those sets
rendered as '?' / tofu. This script closes that gap at build time.

Usage:
    python collect_font_glyphs.py --out <generated_header.h> \
        --root <engine_root> [--check] [--imgui <imgui_draw.cpp>]

Modes:
  --out PATH   Write a generated C++ header (always, unless --check-only).
  --check      Print codepoints used by sources/templates but NOT covered by
               the runtime common set + i18n JSON + built-in punctuation.
               Exit code is 0 even when gaps are found (diagnostic only).
  --check-only Do not write the header (only run the gap report).

The script uses only the Python standard library.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Dict, Set, Tuple

# File suffixes that may contain user-visible UI text.
TEXT_SUFFIXES = {
    ".cpp", ".cc", ".cxx", ".h", ".hpp", ".inl", ".hxx",
    ".json", ".geproj", ".gescene", ".gelua", ".lua", ".txt", ".md",
    ".cfg", ".ini", ".toml",
}

# Always keep these punctuation / symbol ranges even if no source uses them
# (they are used by the runtime hard-coded labels and file dialogs).
BUILTIN_EXTRA = (
    "，。！？：；、“”‘’（）【】《》…—·×÷→←↑↓"
    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    " .,;:!?()[]{}<>/\\|-_+=*#@%&$~^`'\""
)

# Codepoint ranges considered "CJK" for the gap report.
def is_cjk(cp: int) -> bool:
    return (
        0x4E00 <= cp <= 0x9FFF or          # CJK Unified Ideographs
        0x3400 <= cp <= 0x4DBF or          # Extension A
        0x20000 <= cp <= 0x2A6DF or        # Extension B
        0xF900 <= cp <= 0xFAFF or          # Compatibility Ideographs
        0x3000 <= cp <= 0x303F or          # CJK symbols/punctuation
        0xFF00 <= cp <= 0xFFEF             # Halfwidth/Fullwidth forms
    )


def decode_text(raw: bytes) -> str:
    """Decode source text tolerating BOM / GBK-mis-saved files."""
    for enc in ("utf-8-sig", "utf-8", "gb18030", "latin-1"):
        try:
            return raw.decode(enc)
        except UnicodeDecodeError:
            continue
    return raw.decode("utf-8", errors="replace")


def collect_codepoints(text: str) -> Set[int]:
    return {ord(ch) for ch in text if ord(ch) >= 0x20}


def parse_imgui_common(path: Path) -> Set[int]:
    """Decode ImGui's accumulative-offset table (GetGlyphRangesChineseSimplifiedCommon)."""
    if not path or not path.exists():
        return set()
    try:
        src = path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return set()
    m = re.search(
        r"accumulative_offsets_from_0x4E00\[\]\s*=\s*\{(.*?)\};",
        src, re.S,
    )
    if not m:
        return set()
    nums = [int(x) for x in re.findall(r"-?\d+", m.group(1))]
    cps: Set[int] = set()
    base = 0x4E00
    for off in nums:
        base += off
        cps.add(base)
    return cps


def iter_scan_files(root: Path):
    # docs/ is intentionally excluded: markdown is never rendered by the editor
    # font, and rare documentation characters would only bloat the atlas.
    for sub in ("src", "assets/i18n", "templates"):
        base = root / sub
        if not base.exists():
            continue
        for p in base.rglob("*"):
            if not p.is_file():
                continue
            if p.suffix.lower() in TEXT_SUFFIXES:
                # Skip generated / build artifact trees if any.
                rel = p.relative_to(root)
                if any(part in ("build_agent", "build", ".toolchain", "third_party",
                                "node_modules", ".git") for part in rel.parts):
                    continue
                yield p


def collect(root: Path) -> Tuple[Set[int], Dict[int, Set[str]]]:
    all_cps: Set[int] = set()
    # cp -> set of relative files (only CJK, for the diagnostic report)
    cjk_files: Dict[int, Set[str]] = {}
    for p in iter_scan_files(root):
        try:
            text = decode_text(p.read_bytes())
        except OSError:
            continue
        rel = str(p.relative_to(root)).replace("\\", "/")
        for cp in collect_codepoints(text):
            all_cps.add(cp)
            if is_cjk(cp):
                cjk_files.setdefault(cp, set()).add(rel)
    for ch in BUILTIN_EXTRA:
        all_cps.add(ord(ch))
    return all_cps, cjk_files


def compress_ranges(cps: Set[int]):
    ordered = sorted(cps)
    ranges = []
    i = 0
    while i < len(ordered):
        first = last = ordered[i]
        i += 1
        while i < len(ordered) and ordered[i] == last + 1:
            last = ordered[i]
            i += 1
        ranges.append((first, last))
    return ranges


def write_header(out: Path, cps: Set[int], root: Path) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    ranges = compress_ranges(cps)
    lines = []
    lines.append("// AUTO-GENERATED by scripts/collect_font_glyphs.py. DO NOT EDIT.")
    lines.append(f"// Source roots: src/, assets/i18n/, templates/  (engine: {root})")
    lines.append(f"// Codepoints: {len(cps)}; ranges: {len(ranges)}")
    lines.append("#pragma once")
    lines.append("#include <cstdint>")
    lines.append("")
    lines.append("namespace ge::editor::font_glyphs {")
    lines.append("")
    lines.append("// Sorted unique codepoints used by any scanned editable text.")
    lines.append("static const std::uint32_t kCodepoints[] = {")
    # Emit the raw sorted list (dedup happens at runtime anyway).
    for i in range(0, len(sorted(cps)), 16):
        chunk = sorted(cps)[i:i + 16]
        lines.append("    " + ", ".join(f"0x{c:04X}" for c in chunk) + ",")
    lines.append("};")
    lines.append(f"static const std::size_t kCodepointCount = {len(cps)};")
    lines.append("")
    lines.append("// Compressed [first,last] ranges, terminated by {0,0}.")
    lines.append("static const std::uint32_t kRanges[][2] = {")
    for first, last in ranges:
        lines.append(f"    {{0x{first:04X}, 0x{last:04X}}},")
    lines.append("    {0, 0},")
    lines.append("};")
    lines.append("} // namespace ge::editor::font_glyphs")
    lines.append("")
    out.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def gap_report(root: Path, cjk_files: Dict[int, Set[str]], common: Set[int],
               i18n_cps: Set[int]) -> int:
    covered = set(common) | i18n_cps | {ord(c) for c in BUILTIN_EXTRA}
    gaps = {cp: files for cp, files in cjk_files.items() if cp not in covered}
    print(f"[font-glyphs] scanned CJK codepoints: {len(cjk_files)}")
    print(f"[font-glyphs] common table: {len(common)}; i18n: {len(i18n_cps)}")
    print(f"[font-glyphs] uncovered CJK codepoints: {len(gaps)}")
    if gaps:
        # Group by file for an actionable report.
        by_file: Dict[str, Set[int]] = {}
        for cp, files in gaps.items():
            for f in files:
                by_file.setdefault(f, set()).add(cp)
        for f in sorted(by_file):
            chars = "".join(chr(c) for c in sorted(by_file[f]))
            cps = ", ".join(f"U+{c:04X}" for c in sorted(by_file[f]))
            print(f"  - {f}: {chars}  [{cps}]")
    return len(gaps)


def load_i18n_codepoints(root: Path) -> Set[int]:
    cps: Set[int] = set()
    for name in ("zh-CN.json", "en-US.json"):
        p = root / "assets" / "i18n" / name
        if not p.exists():
            continue
        try:
            data = json.loads(decode_text(p.read_bytes()))
        except (OSError, json.JSONDecodeError):
            continue
        stack = [data]
        while stack:
            node = stack.pop()
            if isinstance(node, str):
                cps.update(collect_codepoints(node))
            elif isinstance(node, dict):
                stack.extend(node.values())
            elif isinstance(node, list):
                stack.extend(node)
    return cps


def main() -> int:
    ap = argparse.ArgumentParser(description="Collect editor font glyph codepoints.")
    ap.add_argument("--root", default=".", help="Engine root (contains src/).")
    ap.add_argument("--out", default="", help="Generated C++ header path.")
    ap.add_argument("--check", action="store_true", help="Report uncovered CJK chars.")
    ap.add_argument("--check-only", action="store_true", help="Only run the report.")
    ap.add_argument("--imgui", default="", help="Path to imgui_draw.cpp for common table.")
    args = ap.parse_args()

    root = Path(args.root).resolve()
    cps, cjk_files = collect(root)
    i18n_cps = load_i18n_codepoints(root)

    common = set()
    imgui = Path(args.imgui) if args.imgui else (
        root / ".toolchain" / "deps_cache" / "imgui" / "imgui_draw.cpp"
    )
    if imgui.exists():
        common = parse_imgui_common(imgui)

    if args.check or args.check_only:
        gap_report(root, cjk_files, common, i18n_cps)

    if not args.check_only and args.out:
        out = Path(args.out).resolve()
        write_header(out, cps, root)
        print(f"[font-glyphs] wrote {out} ({len(cps)} codepoints)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
