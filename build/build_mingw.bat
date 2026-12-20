@echo off
chcp 65001 >nul
rem 需要 MinGW-w64（gcc / windres 在 PATH 里），例如 MSYS2 的 mingw64
setlocal
pushd "%~dp0..\src"

echo [1/3] 编译资源（必须 --codepage=65001，否则中文变乱码）
windres --codepage=65001 app.rc -O coff -o app_res.o
if errorlevel 1 goto fail

echo [2/3] 链接图形界面版
gcc -O2 -s -D_WIN32_WINNT=0x0601 -DUNICODE -D_UNICODE -o "..\release\NBT文本互转结构文件.exe" gui_win.c app_res.o -mwindows -lcomctl32 -lcomdlg32 -lshell32 -lole32 -lgdi32 -luser32
if errorlevel 1 goto fail

echo [3/3] 编译命令行版（可选）
gcc -O2 -s -o "..\release\box_cli.exe" cli.c -lm

echo 完成：..\release\
popd
exit /b 0

:fail
echo 编译失败，请确认 MinGW-w64 已安装且在 PATH 中。
popd
exit /b 1
