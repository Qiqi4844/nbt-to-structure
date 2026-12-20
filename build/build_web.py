#!/usr/bin/env python3
"""把 src/ 里的 template.html + states.json + core.js + ui.js 合成单文件 HTML。

用法：
    python3 build/build_web.py
输出：
    release/NBT文本互转结构文件.html  （网页单文件版）
"""
import pathlib

root = pathlib.Path(__file__).resolve().parent
src = root.parent / "src"

tpl = (src / "template.html").read_text(encoding="utf-8")
core = (src / "core.js").read_text(encoding="utf-8")
ui = (src / "ui.js").read_text(encoding="utf-8")
states = (src / "states.json").read_text(encoding="utf-8").strip()

core = "const BLOCK_STATES = %s;\n%s" % (states, core)
out = tpl.replace("/*__CORE__*/", core).replace("/*__UI__*/", ui)

target = root.parent / "release" / "NBT文本互转结构文件.html"
target.write_text(out, encoding="utf-8")
print("written", target, len(out))
