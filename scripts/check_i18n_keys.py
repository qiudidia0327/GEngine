#!/usr/bin/env python3
"""Local i18n integrity checker for the GEngine editor UI module (agent-only helper).

Checks:
  1. assets/i18n/zh-CN.json and en-US.json have identical key sets and no empty values.
     src/**/i18n/<lang>.json fragments are merged into the view (same rule as
     scripts/merge_i18n_fragments.py) so new fragment keys count as present.
  2. Every literal tr("key") / trf("key", ...) call in src/**/*.cpp|*.h exists in the
     merged zh-CN and en-US tables. Dynamic keys (tr(WorkspaceKey(...))) are skipped.

Usage:
  python scripts/check_i18n_keys.py            # report only, exit 0
  python scripts/check_i18n_keys.py --strict   # exit 1 when problems are found

The script is stdlib-only and never writes files.
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

LANGS = ("zh-CN", "en-US")
TR_RE = re.compile(r'\btrf?\s*\(\s*"([^"]+)"')
SCAN_SUFFIXES = (".cpp", ".cc", ".cxx", ".h", ".hpp", ".inl")


def load_json(path: Path):
    try:
        text = path.read_text(encoding="utf-8-sig")
        doc = json.loads(text)
    except FileNotFoundError:
        return None, f"missing file: {path}"
    except Exception as exc:  # noqa: BLE001
        return None, f"parse error in {path}: {exc}"
    if not isinstance(doc, dict):
        return None, f"top-level JSON must be an object: {path}"
    return doc, None


def merged_table(repo: Path, lang: str):
    """Main assets table plus every src/**/i18n/<lang>.json fragment."""
    merged: dict[str, str] = {}
    main_path = repo / "assets" / "i18n" / f"{lang}.json"
    doc, err = load_json(main_path)
    if err:
        return None, err
    merged.update(doc)
    fragments = sorted((repo / "src").glob(f"**/i18n/{lang}.json"))
    for frag in fragments:
        fdoc, ferr = load_json(frag)
        if ferr:
            return None, ferr
        for key, value in fdoc.items():
            if not isinstance(value, str):
                return None, f"non-string value for '{key}' in {frag}"
            merged[key] = value
    return merged, fragments


def strip_comments(text: str) -> str:
    """Remove // line and /* block */ comments while preserving string literals."""
    out: list[str] = []
    i, n = 0, len(text)
    quote = ""
    while i < n:
        ch = text[i]
        if quote:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if ch == quote:
                quote = ""
            i += 1
            continue
        if ch in ('"', "'"):
            quote = ch
            out.append(ch)
            i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            i += 2
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def scan_tr_keys(repo: Path):
    """Return {key: set(files)} for literal tr()/trf() first arguments."""
    used: dict[str, set[str]] = {}
    src_root = repo / "src"
    for path in sorted(src_root.rglob("*")):
        if not path.is_file() or path.suffix.lower() not in SCAN_SUFFIXES:
            continue
        try:
            text = path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        text = strip_comments(text)
        for match in TR_RE.finditer(text):
            key = match.group(1)
            used.setdefault(key, set()).add(path.relative_to(repo).as_posix())
    return used


def main() -> int:
    strict = "--strict" in sys.argv
    repo = Path(__file__).resolve().parents[1]
    problems = 0

    tables: dict[str, dict[str, str]] = {}
    for lang in LANGS:
        table, info = merged_table(repo, lang)
        if table is None:
            print(f"[i18n-check] ERROR {info}")
            return 2
        tables[lang] = table
        frags = info
        print(f"[i18n-check] {lang}: {len(table)} keys ({len(frags)} fragment files)")

    zh, en = tables["zh-CN"], tables["en-US"]
    only_zh = sorted(set(zh) - set(en))
    only_en = sorted(set(en) - set(zh))
    if only_zh:
        problems += 1
        print(f"[i18n-check] FAIL keys only in zh-CN ({len(only_zh)}): {only_zh[:20]}")
    if only_en:
        problems += 1
        print(f"[i18n-check] FAIL keys only in en-US ({len(only_en)}): {only_en[:20]}")

    empty_zh = sorted(k for k, v in zh.items() if not v.strip())
    empty_en = sorted(k for k, v in en.items() if not v.strip())
    if empty_zh:
        problems += 1
        print(f"[i18n-check] FAIL empty zh-CN values: {empty_zh[:20]}")
    if empty_en:
        problems += 1
        print(f"[i18n-check] FAIL empty en-US values: {empty_en[:20]}")

    used = scan_tr_keys(repo)
    missing_zh = sorted(k for k in used if k not in zh)
    missing_en = sorted(k for k in used if k not in en)
    if missing_zh:
        problems += 1
        print(f"[i18n-check] FAIL {len(missing_zh)} tr() keys missing in zh-CN:")
        for key in missing_zh:
            files = ", ".join(sorted(used[key])[:3])
            print(f"    {key}   <- {files}")
    if missing_en:
        problems += 1
        print(f"[i18n-check] FAIL {len(missing_en)} tr() keys missing in en-US:")
        for key in missing_en:
            files = ", ".join(sorted(used[key])[:3])
            print(f"    {key}   <- {files}")

    print(f"[i18n-check] scanned {len(used)} distinct literal tr() keys across src/")
    if problems == 0:
        print("[i18n-check] OK: zh/en aligned, no empty values, all literal tr() keys present.")
        return 0
    print(f"[i18n-check] {problems} problem group(s) found.")
    return 1 if strict else 0


if __name__ == "__main__":
    sys.exit(main())
