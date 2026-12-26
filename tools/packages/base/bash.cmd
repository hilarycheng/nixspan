@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0home" || exit /b 1
set "PATH=/bin"
set "TERM=xterm-256color"
set "LANG=C.UTF-8"
set "TEMP=%~dp0tmp"
set "TMP=%TEMP%"
"%~dp0bin\bash.exe" -i
exit /b %errorlevel%
