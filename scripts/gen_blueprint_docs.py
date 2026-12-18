#!/usr/bin/env python3
"""Generate docs/blueprint_nodes.md from docs/blueprint_nodes_registry.json.

The registry JSON is exported by the engine (BlueprintNodeRegistry::ToJson, written by
tests/unit/TestBlueprint.cpp or an editor export) and is also used as AI context.

Usage:
    python scripts/gen_blueprint_docs.py [registry.json] [output.md]
"""

import json
import os
import sys


def main() -> int:
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    registry_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(repo, "docs", "blueprint_nodes_registry.json")
    out_path = sys.argv[2] if len(sys.argv) > 2 else os.path.join(repo, "docs", "blueprint_nodes.md")
    if not os.path.exists(registry_path):
        print(f"[gen_blueprint_docs] registry not found: {registry_path}")
        return 0

    with open(registry_path, "r", encoding="utf-8") as f:
        data = json.load(f)

    lines = ["# GEngine 蓝图节点参考", "",
             f"API version: {data.get('api_version', 'unknown')}", "",
             "> 由 `scripts/gen_blueprint_docs.py` 从 `BlueprintNodeRegistry` 自动生成。", ""]
    for category in sorted(data.get("categories", {}).keys()):
        lines.append(f"## {category}")
        lines.append("")
        lines.append("| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |")
        lines.append("|---|---|---|---|---|---|---|")
        for node in data["categories"][category]:
            dep = " (deprecated)" if node.get("deprecated") else ""
            ins = ", ".join(f"{p['name']}:{p['type']}" for p in node.get("inputs", []))
            outs = ", ".join(f"{p['name']}:{p['type']}" for p in node.get("outputs", []))
            lines.append(
                f"| `{node['type']}`{dep} | {node.get('title', '')} | "
                f"{'是' if node.get('pure') else '否'} | "
                f"{any(p['name'] == 'exec' for p in node.get('inputs', []))} | "
                f"{ins} | {outs} | {node.get('description', '')} |"
            )
        lines.append("")

    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    print(f"[gen_blueprint_docs] wrote {out_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
