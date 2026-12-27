@echo off
rem 三端编译脚本 · Windows exe（在 Windows 上用 MinGW-w64 / MSYS2 编译）
rem
rem 需要：MSYS2 的 mingw-w64-x86_64 工具链（gcc、windres 在 PATH 里）
rem 用法：双击，或在 cmd 里执行 build\build_mingw.bat
rem 产出：包根目录 NBT文本互转结构文件.exe
setlocal
cd /d "%~dp0"
cd ..
set ROOT=%cd%
cd src

echo [1/2] 编译资源 app.rc -^> app_res.o
windres app.rc -O coff -o app_res.o || goto :err

echo [2/2] 编译 exe
gcc -O2 -s -D_WIN32_WINNT=0x0601 -DUNICODE -o "%ROOT%\NBT文本互转结构文件.exe" gui_win.c app_res.o -mwindows -lcomctl32 -lcomdlg32 -lshell32 -lole32 -lgdi32 -luser32 -luxtheme || goto :err

echo 完成：%ROOT%\NBT文本互转结构文件.exe
dir "%ROOT%\NBT文本互转结构文件.exe"
goto :eof

:err
echo 编译失败：检查 MinGW-w64 工具链是否在 PATH 里
exit /b 1
