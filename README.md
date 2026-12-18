# reNewMsys

reNewMsys implements a small subset of POSIX process and pipe operations in C17 on Windows x64. The current runtime uses a single thread and runs inside the `nsh` test harness. Running upstream Bash and Fish remains a [project goal](DESIGN.md).

## Build

Install the Visual Studio C++ x64 build tools and the Windows SDK. From the project root, use a non-elevated PowerShell session.

```powershell
.\build.cmd
```

The build produces `build\nsh.exe` and its companion executables in `build\native\`. Keep them together. The build does not run tests.

## Source layout

| Path | Purpose |
| --- | --- |
| [include/posix.h](include/posix.h) | Process, descriptor, and pipe API |
| [src/runtime.c](src/runtime.c) | Native process creation, fork, waiting, and I/O |
| [src/nt-process.h](src/nt-process.h) | Private x64 NT process declarations shared by the runtime and launcher |
| [src/terminal.h](src/terminal.h) | Shared request and reply format for the test harness |
| [tests/](tests/README.md) | API checks, the nsh test shell, and helper programs |

## Scope

The runtime depends on private NT interfaces. Compatibility across Windows versions remains unverified. It supports direct children, synchronous pipes, and a fixed set of test executables. It does not implement general `execve()`, signals, or job control.

Use a standard account and keep Windows security features enabled. Limit process management to verified children created by the test harness.
