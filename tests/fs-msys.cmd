@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0.." || exit /b 1
set "MSYS=winsymlinks:sys"
"C:\msys64\usr\bin\bash.exe" --noprofile --norc tests/compare.sh fs
exit /b %errorlevel%
