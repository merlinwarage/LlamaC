@echo off
rem Build llamac - run from the "x64 Native Tools Command Prompt for VS 2022", in the repo root.
rem First compiles and runs the portable tests (tests\*_tests.c, in %TEMP%\llamac-tests); a test that fails or does
rem not compile stops the build. "build.bat notests" skips them.
rem /MANIFEST:EMBED puts the manifest (Common Controls v6 from the #pragma in win_base.h, asInvoker) inside the exe,
rem so tooltips, cue banners and themed controls work wherever the exe is copied - no llamac.exe.manifest needed.
rem /WX: a compiler or linker warning fails the build (baseline: no warnings).
setlocal
if /i "%~1"=="notests" goto build
set "TD=%TEMP%\llamac-tests"
set "SKIPPED="
if not exist "%TD%" mkdir "%TD%"
echo Running tests...
for %%T in (textops toolcall request skills kb loop update chart privacy mddoc kbvec prompts checkpoint) do (
    call :test %%T || exit /b 1
)
rem docs_tests reads fixture files that tests\make_doc_fixtures.py writes: skipped when Python does not run
python tests\make_doc_fixtures.py "%TD%\docfix" >nul 2>nul
if errorlevel 1 (
    echo   docs_tests: skipped ^(python tests\make_doc_fixtures.py did not run^)
    set "SKIPPED= - docs_tests SKIPPED (no Python)"
) else (
    call :test docs "%TD%\docfix" || exit /b 1
)
echo All tests passed%SKIPPED%.

:build
rem the exe's version details (res\llamac.rc) come from the LLAMAC_VERSION line in llamac.c: L"5.9.4" -> 5,9,4,0 and "5.9.4"
set "VER="
set "VNUM="
for /f tokens^=2^ delims^=^" %%V in ('findstr /b /c:"#define LLAMAC_VERSION " llamac.c') do set "VER=%%V"
for /f "tokens=1-3 delims=." %%A in ("%VER%") do set "VNUM=%%A,%%B,%%C,0"
echo %VER%| findstr /r /x "[0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*" >nul
if errorlevel 1 (
    echo FAILED: LLAMAC_VERSION in llamac.c is not of the form L"1.2.3"
    exit /b 1
)
rc /nologo /d LLAMAC_VER_NUM=%VNUM% /d LLAMAC_VER_STR=\"%VER%\" /fo res\llamac.res res\llamac.rc
if errorlevel 1 exit /b 1
cl /nologo /O2 /GL /Gy /GF /GS /W3 /WX /utf-8 llamac.c res\llamac.res /link /WX /LTCG /OPT:REF /OPT:ICF /MANIFEST:EMBED "/MANIFESTUAC:level='asInvoker' uiAccess='false'" /out:dist\llamac.exe
if errorlevel 1 exit /b 1
echo Built dist\llamac.exe
exit /b 0

rem :test <name> [arg] - builds tests\<name>_tests.c (the old exe is deleted first, so a test that no longer compiles
rem cannot report old results), runs it and prints its last line; exit code 1 on a compile error or a failed check
:test
del "%TD%\%1_tests.exe" "%TD%\%1_tests.obj" 2>nul
cl /nologo /W3 /WX /utf-8 "/Fe%TD%\%1_tests.exe" "/Fo%TD%\%1_tests.obj" tests\%1_tests.c >"%TD%\%1_build.log" 2>&1
if errorlevel 1 (
    type "%TD%\%1_build.log"
    echo FAILED: tests\%1_tests.c does not compile ^(warnings count as errors: /WX^)
    exit /b 1
)
"%TD%\%1_tests.exe" %2 >"%TD%\%1_run.log" 2>&1
if errorlevel 1 (
    type "%TD%\%1_run.log"
    echo FAILED: tests\%1_tests.c
    exit /b 1
)
set "LAST="
for /f "usebackq delims=" %%L in ("%TD%\%1_run.log") do set "LAST=%%L"
echo   %1_tests: %LAST%
exit /b 0
