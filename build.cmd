@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0" || exit /b 1
if not "%~2"=="" exit /b 2
if not "%~1"=="" if /i not "%~1"=="nsh" exit /b 2
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" goto compile
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" exit /b 2
set "vsdir="
for /f "usebackq delims=" %%i in (`"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vsdir=%%i"
if not defined vsdir exit /b 2
call "%vsdir%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 2
:compile
if not exist build mkdir build
if not exist build exit /b 1
set "CC=cl.exe /nologo /TC /Iinclude /Isrc /std:c17 /utf-8 /W4 /WX /O2 /GS /sdl /guard:cf /D_WIN32_WINNT=0x0A00 /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE"
set "LD=/link /INCREMENTAL:NO /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /CETCOMPAT /WX"
if not exist build\native mkdir build\native || exit /b 1
set "NTLD=%LD% ntdll.lib /SUBSYSTEM:NATIVE /ENTRY:entry"
%CC% /DNATIVE /MT /Fo:build\native\ /Fe:build\native\core.exe src\runtime.c tests\nsh\shell.c tests\check.c %NTLD% || exit /b 1
for %%a in (0:empty 1:true 2:send 3:recv) do for /f "tokens=1,2 delims=:" %%i in ("%%a") do (
%CC% /DNATIVE /MT /DOP=%%i /Fo:build\native\%%j.obj /Fe:build\native\%%j.exe tests\nsh\helper.c %NTLD% || exit /b 1
)
dumpbin /dependents build\native\core.exe
%CC% /MT /Fo:build\native\broker.obj /Fe:build\nsh.exe tests\nsh\broker.c %LD% advapi32.lib ntdll.lib bcrypt.lib || exit /b 1
exit /b 0
