#!/bin/bash
# 三端编译脚本 · Windows exe（在 Linux / macOS 上用 MinGW-w64 交叉编译）
#
# 需要：mingw-w64（x86_64-w64-mingw32-gcc、x86_64-w64-mingw32-windres）
#   Debian/Ubuntu: apt install mingw-w64
#   macOS:         brew install mingw-w64
#
# 用法：bash build/build_linux_cross.sh
# 产出：包根目录 NBT文本互转结构文件.exe
set -e
cd "$(dirname "$0")"
ROOT=$(cd .. && pwd)
SRC="$ROOT/src"

: "${CROSS:=x86_64-w64-mingw32-}"
command -v "${CROSS}gcc" >/dev/null 2>&1 || { echo "找不到 ${CROSS}gcc，先装 mingw-w64"; exit 1; }

cd "$SRC"
echo "[1/2] 编译资源 app.rc -> app_res.o"
"${CROSS}windres" app.rc -O coff -o app_res.o

echo "[2/2] 编译 exe"
"${CROSS}gcc-posix" -O2 -s -D_WIN32_WINNT=0x0601 -DUNICODE \
  -o "$ROOT/NBT文本互转结构文件.exe" gui_win.c app_res.o \
  -mwindows -lcomctl32 -lcomdlg32 -lshell32 -lole32 -lgdi32 -luser32 -luxtheme

ls -l "$ROOT/NBT文本互转结构文件.exe"
echo "完成：NBT文本互转结构文件.exe"
