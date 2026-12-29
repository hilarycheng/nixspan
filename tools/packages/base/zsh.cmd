@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0home" || exit /b 1
if not exist "%~dp0bin\zsh.exe" goto missing
if not exist "%~dp0bin\zsh.nx.dll" goto missing
set "PATH=/bin"
set "TERM=xterm-256color"
set "LANG=C.UTF-8"
set "TEMP=%~dp0tmp"
set "TMP=%TEMP%"
"%~dp0bin\bash.exe" -c "zsh -i"
exit /b %errorlevel%

:missing
echo Extract the matching Repo ZIP, then run pacman -S zsh in fish.cmd or bash.cmd. 1>&2
exit /b 1
