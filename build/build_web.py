#!/usr/bin/env python3
"""三端编译脚本 · 网页版

把 src/ 里的 template.html + states.json + blockids.json + core.js + ui.js
合成单文件网页，输出到包根目录。

用法：python3 build/build_web.py
产出：NBT文本互转结构文件.html（安卓 APK 也直接拿它当页面）
"""
import pathlib

here = pathlib.Path(__file__).resolve().parent
src = here.parent / "src"
root = here.parent


def read(name):
    return (src / name).read_text(encoding="utf-8")


tpl = read("template.html")
core = read("core.js")
ui = read("ui.js")
states = read("states.json").strip()
blockids = read("blockids.json").strip()

core = "const BLOCK_STATES = %s;\nconst BLOCK_IDS = new Set(%s);\n%s" % (states, blockids, core)
out = tpl.replace("/*__CORE__*/", core).replace("/*__UI__*/", ui)

target = root / "NBT文本互转结构文件.html"
target.write_text(out, encoding="utf-8")
print("已生成", target.name, "：", len(out), "字符")
