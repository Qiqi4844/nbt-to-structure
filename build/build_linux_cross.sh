#!/usr/bin/env bash
# 在 Linux 上交叉编译到 Windows x64（需要 mingw-w64）
# Debian/Ubuntu: sudo apt install gcc-mingw-w64-x86-64
set -e
cd "$(dirname "$0")/../src"

echo "[1/3] 编译资源"
x86_64-w64-mingw32-windres --codepage=65001 app.rc -O coff -o app_res.o

echo "[2/3] 链接图形界面版"
x86_64-w64-mingw32-gcc -O2 -s -D_WIN32_WINNT=0x0601 -DUNICODE -D_UNICODE \
  -o "../release/NBT文本互转结构文件.exe" gui_win.c app_res.o \
  -mwindows -lcomctl32 -lcomdlg32 -lshell32 -lole32 -lgdi32 -luser32

echo "[3/3] 编译命令行版（可选）"
x86_64-w64-mingw32-gcc -O2 -s -o "../release/box_cli.exe" cli.c -lm

rm -f app_res.o
echo "完成：release/"
