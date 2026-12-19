@echo off
rem Build the Kanban app with MSVC (x64 Native Tools prompt, or after vcvars64.bat).
rem First builds and runs the headless tests; a failure stops before the exe is touched.
rem   build.bat           tests + ..\dist\kanban.exe
rem   build.bat notests   skip the tests
setlocal
cd /d "%~dp0"
if not exist obj mkdir obj
set CFLAGS=/nologo /O2 /W4 /wd4204 /utf-8 /Fo:obj\
set CORE=src\json.c src\store.c src\mcp.c

if /i "%1"=="notests" goto app
cl %CFLAGS% %CORE% tests\kanban_tests.c /Fe:obj\kanban_tests.exe /link ws2_32.lib user32.lib || exit /b 1
"%~dp0obj\kanban_tests.exe" || exit /b 1

:app
rem the file icon (res\kanban.ico from res\make_icon.py)
rc /nologo /fo obj\kanban.res res\kanban.rc || exit /b 1
cl %CFLAGS% /GL %CORE% src\gfx.c src\gui.c src\main.c obj\kanban.res /Fe:..\dist\kanban.exe /link /LTCG /SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup /MANIFEST:EMBED /MANIFESTINPUT:src\kanban.manifest ws2_32.lib user32.lib gdi32.lib shell32.lib dwmapi.lib uxtheme.lib advapi32.lib || exit /b 1
echo Build OK: ..\dist\kanban.exe
