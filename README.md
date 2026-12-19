# Nixspan

Nixspan provides a small POSIX SDK and a single-threaded C17 runtime for Windows x64 Native programs.
Programs can link the runtime independently of the `nsh` test shell.
The [Fish 4.9.3 build](tests/README.md#fish-shell-checks) runs the upstream parser and interactive reader on Windows.
Its Rust SDK launches Native tools from a private `/bin`.
See [interactive colors and drive completion](tests/README.md#interactive-color-and-drive-completion) for optional Fish settings.
After `llvm.cmd fish-shell`, start a private session from PowerShell with the [packaged profile](ports/fish/4.9.3/session.fish).

```powershell
.\build\clang\fish.exe -N -P -i -C 'source (path dirname (status fish-path))/share/nixspan/session.fish'
```

In a trusted Git repository, `set -g NIXSPAN_GIT_PROMPT 1` enables the branch prompt when MinGit is installed.

[GNU Bash 5.3.20](tests/README.md#gnu-bash) is a second, independent shell with GNU Readline and a Native interpreter.
It starts in a confined working directory and supports command Tab, PIPESTATUS, pipefail and foreground Ctrl+C.
Full Bash job control remains unsupported.
See the [sbase build and verification steps](tests/README.md#upstream-sbase-checks) and [project goals](DESIGN.md).

## Build

Install the Visual Studio C++ x64 build tools and the Windows SDK. From the project root, use a non-elevated PowerShell session.

```powershell
.\build.cmd
```

Use `.\build.cmd lib` to build only `build\renew.lib`.
For LLVM builds, `.\build.cmd launchers` builds just `build\runner.exe` and `build\nsh.exe` with MSVC.
Run it before `.\llvm.cmd sbase` on a clean checkout. LLVM builds the accompanying Native programs.
The full MSVC build also creates those programs under `build\native\`.
Keep these relative paths intact. The MSVC build commands do not run tests.

## Run the standalone example

[fork.c](tests/fork.c) uses `main(void)`, `<unistd.h>`, and `<sys/wait.h>`. It forks a child, waits for that child, and checks exit status 42. After a full build, run the example and the API checks together.

```powershell
.\build\runner.exe
```

The Win32 runner starts the Native test executables directly. It checks the process and thread handles, IDs, image path, account, and integrity level before resuming each program in a private job. It accepts only the built-in test targets. See [runtime checks](tests/README.md) for benchmarking and shell regression tests.

To compile the same example after a library-only build, run this command from an x64 Developer PowerShell session. The Native subsystem uses the library's `entry` startup routine. Use the runner from a full build to execute the resulting image.

```powershell
cl.exe /nologo /TC /std:c17 /utf-8 /W4 /WX /O2 /GS /sdl /guard:cf /MT /Iinclude /Fo:build\native\fork.obj /Fe:build\native\fork.exe tests\fork.c /link /INCREMENTAL:NO /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /CETCOMPAT /WX ntdll.lib /SUBSYSTEM:NATIVE /ENTRY:entry build\renew.lib
```

## Source layout

| Path | Purpose |
| --- | --- |
| [ports/](ports/) | Versioned recipes, source pins, package profiles and patches |
| [tools/](tools/) | Build drivers, shared host tools and cross compiler setup |
| [include/posix/](include/posix/) and [src/posix/](src/posix/) | Target POSIX headers and implementation for the cross SDK |
| [unistd.h](include/unistd.h), [sys/wait.h](include/sys/wait.h), [sys/types.h](include/sys/types.h) | Public process, descriptor, pipe, and wait declarations |
| [src/startup.c](src/startup.c) | Native entry point and return from main |
| [src/runtime.c](src/runtime.c) | Process IDs, fork, wait, exit, and errno |
| [src/io.c](src/io.c) | Pipe descriptors, handle inheritance, and optional terminal callbacks |
| [src/core/nt-process.h](src/core/nt-process.h) | Private x64 NT process declarations shared by the runtime and launcher |
| [tests/nsh/terminal.h](tests/nsh/terminal.h) | Request and reply format used only by nsh |
| [tests/](tests/README.md) | API checks, the nsh test shell, and helper programs |

## Scope

The library targets single-threaded Native images. It tracks up to eight direct children and 32 descriptor slots, including the three standard streams. Job limits can reduce concurrency further. Pipes work independently. Standard streams return `EBADF` unless the host supplies callbacks, as nsh does.

The runtime implements a subset of libc and uses private NT interfaces.
Its `execve()` launches a Native child and forwards its exit status. The child has a new PID.
The [test shell](tests/README.md#background-jobs-in-nsh) tracks its own background jobs. POSIX signals and full job control remain unsupported.
See [runtime boundaries](tests/README.md#native-runtime-boundaries) for input limits and build checks.
Compatibility across Windows versions remains unverified.

Use a standard account and keep Windows security features enabled. Limit process management to verified children created by the test harness.
