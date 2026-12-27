@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0home" || exit /b 1
set "PATH=/bin"
set "TERM=xterm-256color"
set "LANG=C.UTF-8"
set "TEMP=%~dp0tmp"
set "TMP=%TEMP%"
rem Fish checks the OS before the first prompt. Match SDK uname() until coreutils is installed.
"%~dp0bin\fish.exe" -N -i -C "if not command -sq uname; set -g __fish_uname Windows_NT; end; source /etc/fish/nixspan.fish"
exit /b %errorlevel%
