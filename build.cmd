@echo off
rem  build.cmd -- one-click Orcs & Elves N64 ROM build.
rem
rem  1. put your Orcs & Elves BREW zip, I or II or both, in  input\
rem  2. run this file
rem  3. the ROM appears in  output\  (oe1.z64, oe2.z64)
rem
rem  Extra options are passed straight through, e.g.:
rem     build.cmd --no-audio
setlocal
cd /d "%~dp0"

set "PY=python"
where python >nul 2>&1 || set "PY=py -3"

%PY% app\build_rom.py %*
set "RC=%ERRORLEVEL%"

echo.
if not "%RC%"=="0" (
    echo Build FAILED ^(exit %RC%^).
) else (
    echo Done.  The ROM is in the output folder.
)
pause
exit /b %RC%
