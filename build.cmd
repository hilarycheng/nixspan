@echo off
setlocal EnableExtensions DisableDelayedExpansion
if not "%NX_BUILD_STREAM%"=="1" goto quiet_build
cd /d "%~dp0" || exit /b 1
if not "%~2"=="" exit /b 2
if not "%~1"=="" if /i not "%~1"=="nsh" if /i not "%~1"=="process" if /i not "%~1"=="libc" if /i not "%~1"=="lib" if /i not "%~1"=="launchers" exit /b 2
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
set "CC=cl.exe /nologo /TC /std:c17 /utf-8 /W4 /WX /O2 /GS /sdl /guard:cf /D_WIN32_WINNT=0x0A00 /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE"
set "LD=/link /INCREMENTAL:NO /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /CETCOMPAT /WX"
if not exist build\native mkdir build\native
if not exist build\native exit /b 1
if /i "%~1"=="launchers" goto launchers
set "NCC=%CC% /MT /Iinclude /Isrc /Itests /DNATIVE /Fo:build\native\"
set "NTLD=%LD% ntdll.lib /SUBSYSTEM:NATIVE /ENTRY:entry"
%CC% /MT /Iinclude /Fo:build\native\ /c src\runtime.c src\io.c src\tty.c src\startup.c src\heap.c src\mapping.c src\fs.c src\env.c src\args.c src\exec.c || exit /b 1
set "LCC=%CC% /MT /Oi- /Iinclude\libc /Iinclude /Itests /Fo:build\native\ /DNATIVE"
%LCC% /c src\string.c src\convert.c src\calendar.c src\identity.c src\fnmatch.c src\regex.c src\stream.c src\format.c || exit /b 1
lib.exe /nologo /WX /OUT:build\renew.lib build\native\runtime.obj build\native\io.obj build\native\tty.obj build\native\startup.obj build\native\heap.obj build\native\mapping.obj build\native\fs.obj build\native\env.obj build\native\args.obj build\native\exec.obj build\native\string.obj build\native\convert.obj build\native\calendar.obj build\native\identity.obj build\native\fnmatch.obj build\native\regex.obj build\native\stream.obj build\native\format.obj || exit /b 1
if /i "%~1"=="lib" exit /b 0
%NCC% /c tests\metrics-nt.c || exit /b 1
%LCC% /Fe:build\native\libc-test.exe tests\libc-test.c %LD% build\native\metrics-nt.obj build\renew.lib ntdll.lib /SUBSYSTEM:NATIVE /ENTRY:entry || exit /b 1
dumpbin /dependents build\native\libc-test.exe
if /i "%~1"=="libc" goto runner
%CC% /MT /Iinclude /Fo:build\native\fork.obj /Fe:build\native\fork.exe tests\fork.c %NTLD% build\renew.lib || exit /b 1
%NCC% /Fe:build\native\check.exe tests\check-main.c tests\check.c %NTLD% build\renew.lib || exit /b 1
%NCC% /Fe:build\native\fd-test.exe tests\fd-test.c tests\nsh\jobs.c tests\metrics-nt.c %NTLD% build\renew.lib || exit /b 1
%NCC% /Fe:build\native\process-test.exe tests\process-test.c tests\metrics-nt.c %NTLD% build\renew.lib || exit /b 1
if /i "%~1"=="process" (
dumpbin /dependents build\native\fd-test.exe build\native\process-test.exe
goto runner
)
%NCC% /Fe:build\native\fs-test.exe tests\fs-test.c tests\metrics-nt.c %NTLD% build\renew.lib || exit /b 1
%LCC% /Fe:build\native\io-bench.exe tests\io-bench.c %LD% build\native\metrics-nt.obj build\renew.lib ntdll.lib /SUBSYSTEM:NATIVE /ENTRY:entry || exit /b 1
%NCC% /Fe:build\native\alloc.exe tests\alloc.c %NTLD% build\renew.lib || exit /b 1
%NCC% /DALLOC_BENCH /Fe:build\native\alloc-bench.exe tests\bench.c tests\metrics-nt.c %NTLD% build\renew.lib || exit /b 1
%NCC% /Fe:build\native\bench.exe tests\bench.c tests\metrics-nt.c %NTLD% build\renew.lib || exit /b 1
if not exist build\profile mkdir build\profile
if not exist build\profile exit /b 1
%CC% /MT /Iinclude /Isrc /Itests /DRENEW_PROFILE /Fo:build\profile\ /Fe:build\native\phases.exe src\runtime.c tests\phases.c tests\memory.c tests\handles.c tests\schedule.c tests\metrics-nt.c %NTLD% build\renew.lib || exit /b 1
%NCC% /Fe:build\native\core.exe tests\nsh\core.c tests\nsh\launch.c tests\nsh\shell.c tests\nsh\jobs.c tests\check.c %NTLD% build\renew.lib || exit /b 1
for %%a in (0:empty 1:true 2:send 3:recv) do for /f "tokens=1,2 delims=:" %%i in ("%%a") do (
%CC% /DNATIVE /MT /DOP=%%i /Fo:build\native\%%j.obj /Fe:build\native\%%j.exe tests\nsh\helper.c %NTLD% || exit /b 1
)
dumpbin /dependents build\native\fd-test.exe build\native\process-test.exe build\native\fs-test.exe build\native\alloc.exe build\native\alloc-bench.exe build\native\fork.exe build\native\check.exe build\native\bench.exe build\native\core.exe build\native\phases.exe
:launchers
%CC% /MT /Isrc /Itests /Fo:build\native\broker.obj /Fe:build\nsh.exe tests\nsh\broker.c %LD% advapi32.lib ntdll.lib bcrypt.lib || exit /b 1
:runner
%CC% /MT /Isrc /Fo:build\native\runner.obj /Fe:build\runner.exe tests\runner.c %LD% advapi32.lib ntdll.lib bcrypt.lib dbghelp.lib || exit /b 1
exit /b 0

:quiet_build
call "%~dp0tools\quiet-build.cmd" "%~f0" %*
exit /b %errorlevel%
