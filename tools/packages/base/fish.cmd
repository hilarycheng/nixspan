@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0home" || exit /b 1
set "PATH=/bin"
set "TERM=xterm-256color"
set "LANG=C.UTF-8"
set "TEMP=%~dp0tmp"
set "TMP=%TEMP%"
"%~dp0bin\fish.exe" -N -i -C "source /etc/fish/nixspan.fish"
exit /b %errorlevel%
