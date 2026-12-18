"""Writes docs/ENGINES.md from `tessera describe`, so the reference never drifts."""
import json
import os
import subprocess
import sys

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
cli = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "build", "tessera")
d = json.loads(subprocess.run([cli, "describe"], capture_output=True, text=True, check=True).stdout)["result"]
out = ["# 引擎参考", "", "> 本文件由 `python3 tools/gen_docs.py` 从 `tessera describe` 生成，请勿手改。", ""]


def ops(title, table):
    out.append("| 操作 | 说明 | 参数 |")
    out.append("| --- | --- | --- |")
    for op, spec in table.items():
        params = "<br>".join("`%s`: %s" % (k, v) for k, v in spec.get("params", {}).items()) or "—"
        out.append("| `%s` | %s | %s |" % (title + op, spec["summary"], params.replace("|", "\\|")))
    out.append("")


out += ["## 宿主操作", "", "任何宿主（世界引擎或单独的分支引擎）都支持：", ""]
ops("", d["host_ops"])
world = d["engine"]
out += ["## world", "", world["summary"], ""]
ops("world.", world["ops"])
for name, e in world["branches"].items():
    out += ["## " + name, "", e["summary"], ""]
    out.append("- 读取：" + (", ".join("`%s`" % r for r in e.get("reads", [])) or "—"))
    out.append("- 写入：" + (", ".join("`%s`" % w for w in e.get("writes", [])) or "—"))
    out.append("- 自带 present（渲染数据包）：" + ("是" if e.get("presents") else "否"))
    if e.get("gpu"):
        out.append("- GPU：" + e["gpu"])
    for key in ("kinds", "styles", "types", "themes"):
        if key in e:
            values = [v["id"] if isinstance(v, dict) else v for v in e[key]]
            out.append("- %s：%s" % (key, ", ".join("`%s`" % v for v in values)))
    out.append("")
    ops(name + ".", e["ops"])
open(os.path.join(root, "docs", "ENGINES.md"), "w").write("\n".join(out))
print("docs/ENGINES.md written")
