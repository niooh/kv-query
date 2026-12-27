@echo off
rem Build the portable kv_query CLI with an embedded QuickJS engine.
rem Requires MinGW-w64 GCC on PATH. Output: dist\kv_query.exe beside config.js.
setlocal
set ROOT=%~dp0..
set SRC=%ROOT%\src\terminal
set VENDOR=%SRC%\vendor\quickjs
set DIST=%ROOT%\dist
set CC=gcc

if not exist "%DIST%" mkdir "%DIST%"

"%CC%" -Os -s -Wall -Wextra -o "%DIST%\kv_query.exe" ^
  "%SRC%\kv_query.c" "%SRC%\js_config.c" ^
  "%VENDOR%\quickjs.c" "%VENDOR%\libregexp.c" "%VENDOR%\libunicode.c" "%VENDOR%\dtoa.c" ^
  -I"%SRC%" -I"%VENDOR%" -lm || exit /b 1

if not exist "%DIST%\config.js" copy /Y "%SRC%\data\config.js" "%DIST%\config.js" >nul

echo Built: %DIST%\kv_query.exe
endlocal
