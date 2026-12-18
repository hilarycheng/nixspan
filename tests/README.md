# Runtime checks

Use the [full build](../README.md#build). Run the following commands from the project root in a non-elevated PowerShell session. Keep Windows protection features enabled.

## API checks

```powershell
.\build\runner.exe
.\build\nsh.exe --check
$LASTEXITCODE
```

The runner launches [fork.c](fork.c) and [check.c](check.c) as separate Native programs without nsh. The second command runs the same API checks inside nsh. A successful run returns zero.

The checks cover parent and child IDs, memory isolation after `fork()`, blocking and nonblocking waits, exit status, end of file, and errors for invalid descriptors and broken pipes. On platforms that deliver `SIGPIPE`, the standalone check ignores it within the test process so it can inspect `EPIPE`.

These are integration checks. A failed assertion reports the line number in `check.c`. A launcher or runtime error can also produce a nonzero exit code.

## Compare platforms

Run each command separately outside the sandbox. WSL needs a non-root Linux account and GCC. MSYS2 needs the MSYS build of GCC. The [build script](compare.sh) uses the local MSYS SDK under `build/msys-sdk/usr` when present, then falls back to the system compiler if the local compiler is absent. Adjust the MSYS2 installation path if necessary.

```powershell
wsl.exe -e bash --noprofile --norc tests/compare.sh bench
.\build\runner.exe --bench
& 'C:\msys64\usr\bin\bash.exe' --noprofile --norc tests/compare.sh bench
```

Use `check` instead of `bench` for correctness checks alone on Linux or MSYS2. The script compiles fresh executables in a private directory under `/tmp` on Linux or `build/` on MSYS2 and prints the directory for inspection.

All three platforms compile the same [benchmark](bench.c). Each process alternates the order of two workloads, discards five warmups per workload, and reports the nearest-rank P50 and P95 of 101 samples in microseconds.

| Workload | Timed work |
| --- | --- |
| `fork+wait` | Fork, child exit, parent wait, and exit status verification |
| `pipe+fork+byte+wait` | Create a pipe, fork, transfer one byte, close endpoints, wait, and verify the result |

The [Native timer](metrics-nt.c) reads the performance counter. The [POSIX timer](metrics-posix.c) reads the monotonic clock. Compilation, shell and launcher startup, and reporting are outside the timed intervals. These numbers do not measure shell startup, `execve()`, or isolated kernel fork cost. Record the platform order and repeat with a different order to check for variation.

## Shell checks

The [test shell](nsh/shell.c) accepts an interactive session or one command with `-c`.

```powershell
.\build\nsh.exe -c "true"
.\build\nsh.exe -c "./empty.exe"
.\build\nsh.exe --fork -c "./send.exe | ./recv.exe"
.\build\nsh.exe --verbose
```

The first three commands should exit silently with status zero. The pipeline transfers one byte between [helper programs](nsh/helper.c). In the interactive session, enter `pid` twice to check that the core stays alive. Enter `exit` to leave. Verbose mode writes the core PID, status, and elapsed time to standard error.

The shell accepts only `./empty.exe`, `./true.exe`, `./send.exe`, and `./recv.exe` as external commands. The launcher locates them beside the native core. With `--fork`, a child starts the target in a separate process and forwards its exit status. The target receives a new PID.
