@echo off
setlocal EnableExtensions DisableDelayedExpansion
if not "%NX_BUILD_STREAM%"=="1" goto quiet_build
cd /d "%~dp0" || exit /b 1
if not "%~2"=="" exit /b 2
set "host=C:\msys64\usr\bin\bash.exe"
if not exist "%host%" exit /b 2
if /i "%~1"=="bootstrap" (
    "%host%" --noprofile --norc tools/bootstrap-llvm.sh
    if errorlevel 1 exit /b 1
    exit /b 0
)
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" goto compile
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" exit /b 2
set "vsdir="
for /f "usebackq delims=" %%i in (`"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vsdir=%%i"
if not defined vsdir exit /b 2
call "%vsdir%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 2
:compile
"%host%" --noprofile --norc tools/llvm.sh "%~1"
exit /b %errorlevel%

:quiet_build
call "%~dp0tools\quiet-build.cmd" "%~f0" %*
exit /b %errorlevel%
