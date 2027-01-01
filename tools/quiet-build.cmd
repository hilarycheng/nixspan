@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "NX_BUILD_STREAM=1"
set "logdir=%TEMP%\nx-build-%RANDOM%-%RANDOM%"
mkdir "%logdir%" || exit /b 1
call %* >"%logdir%\build.log" 2>&1
set "rc=%errorlevel%"
if "%rc%"=="0" goto cleanup
echo ERROR %~nx1 (%rc%) 1>&2
powershell.exe -NoProfile -Command "$lines=Get-Content -LiteralPath ($env:logdir+'\build.log') -Tail 60; $msg=$lines | Select-String 'error|fatal|failed' | Select-Object -Last 1; if (!$msg) {$msg=$lines | Select-Object -Last 1}; ([string]$msg) -replace '^(.{180}).+$','$1'" 1>&2
:cleanup
del /q "%logdir%\build.log" >nul 2>&1
rmdir "%logdir%" >nul 2>&1
exit /b %rc%
