# Runtime checks

Build the project using the [build instructions](../README.md#build). Run the following commands from the project root in PowerShell.

## API checks

```powershell
.\build\nsh.exe --check
$LASTEXITCODE
```

A successful run returns zero. [check.c](check.c) exercises real child processes and pipes. It checks parent and child IDs, memory isolation after `fork()`, blocking and nonblocking waits, exit status, end of file, and errors for invalid descriptors and broken pipes.

These are integration checks. A failed assertion reports the line number in `check.c`. A launcher or runtime error can also produce a nonzero exit code.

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
