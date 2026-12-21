#!/usr/bin/env python3
"""Merge per-module i18n fragments into assets/i18n/<lang>.json.

Module editors keep their own keys in:
    src/editor/<module>/i18n/zh-CN.json
    src/editor/<module>/i18n/en-US.json
    (any src/**/i18n/<lang>.json fragment is picked up)

Run from anywhere:
    python scripts/merge_i18n_fragments.py [--check]

--check only reports problems (missing en/zh pairs, duplicate keys, empty values) and
exits non-zero when a problem exists without writing files.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

LANGS = ("zh-CN", "en-US")


def load(path: Path):
    try:
        text = path.read_text(encoding="utf-8-sig")
        doc = json.loads(text)
    except Exception as exc:  # noqa: BLE001
        print(f"[i18n] ERROR parsing {path}: {exc}")
        return None
    if not isinstance(doc, dict):
        print(f"[i18n] ERROR {path}: top-level JSON must be an object")
        return None
    return doc


def main() -> int:
    check_only = "--check" in sys.argv
    repo = Path(__file__).resolve().parents[1]
    src_root = repo / "src"
    problems = 0
    merged = {lang: {} for lang in LANGS}
    sources = {lang: [] for lang in LANGS}

    for lang in LANGS:
        main_path = repo / "assets" / "i18n" / f"{lang}.json"
        doc = load(main_path) if main_path.exists() else {}
        if doc is None:
            return 2
        merged[lang].update(doc)
        frags = sorted((src_root).glob(f"**/i18n/{lang}.json"))
        for frag in frags:
            fdoc = load(frag)
            if fdoc is None:
                problems += 1
                continue
            for k, v in fdoc.items():
                if not isinstance(v, str) or not v.strip():
                    print(f"[i18n] ERROR empty/non-string value for '{k}' in {frag}")
                    problems += 1
                    continue
                if k in merged[lang] and merged[lang][k] != v:
                    print(f"[i18n] note: '{k}' overwritten by {frag.relative_to(repo)}")
                merged[lang][k] = v
            sources[lang].append(frag.relative_to(repo).as_posix())

    zh, en = merged["zh-CN"], merged["en-US"]
    only_zh = sorted(set(zh) - set(en))
    only_en = sorted(set(en) - set(zh))
    if only_zh:
        print(f"[i18n] WARN keys missing in en-US ({len(only_zh)}): {only_zh[:12]}")
    if only_en:
        print(f"[i18n] WARN keys missing in zh-CN ({len(only_en)}): {only_en[:12]}")
    if only_zh or only_en:
        problems += 1

    print(f"[i18n] fragments: {sources}")
    print(f"[i18n] zh-CN strings: {len(zh)}, en-US strings: {len(en)}")
    if check_only:
        return 1 if problems else 0
    for lang in LANGS:
        out = repo / "assets" / "i18n" / f"{lang}.json"
        out.write_text(json.dumps(merged[lang], ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(f"[i18n] wrote {out.relative_to(repo)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())