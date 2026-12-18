@echo off
rem Build the Kanban app with MSVC.
cl /nologo /std:c11 /W3 json.c kanban.c /Fe:..\dist\kanban.exe ws2_32.lib user32.lib gdi32.lib /link /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup || exit /b 1
echo Build OK: kanban.exe
