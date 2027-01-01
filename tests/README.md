# Runtime checks

Run [full acceptance](../docs/performance-acceptance.md) with `./test.sh` on the Linux controller.
Use `--local` for controller tests and `--progress` for stage updates.
Standalone test scripts return 0 with empty stdout and stderr on success.
Failures return a nonzero code and a short message with relevant traceback locations.
The SSH launcher, compiler wrapper and native probes exchange data with their callers.
Run `./test.sh --report` for stage updates and the report path. Statistics stay in the report.
Standalone benchmarks append successful measurements to `build/performance.jsonl`.
Full acceptance writes `build/acceptance-summary.json`. Offline comparisons write `build/offline-summary.json`.
Temporary captures and intermediate CSV files are removed after their consumers finish.

The individual Windows commands below are dedicated diagnostics.
Windows lifecycle and prompt measurements use the installed Native Fish pair and its worker pool.
The creation benchmark measures direct process creation and Native Fish prompt execution.
The runner stages the installation from `build/newinstall` and verifies the pair before measurement.
Linux and MSYS2 Fish provide separate reference measurements.

Use the [full build](../README.md#build). Run the following commands from the project root in a non-elevated PowerShell session. Keep Windows protection features enabled.

## API checks

### POSIX SDK and packaged shells

Run these checks on Windows as the ordinary installation owner. Use a trusted split release.

```cmd
llvm.cmd posix-sdk
python -B tests/lifecycle/sdk_session.py build/releases-096
```

The SDK probe repeats the file, signal and process checks four times.
Each pass compares open descriptors, live heap allocations and Windows handle counts.
It tests a renamed directory, partial unlocks, conflicts, table exhaustion and descriptor aliases.
A fork inherits the signal mask and starts without the parent's pending signals.
An exec closes descriptors with `FD_CLOEXEC`. Other pipe writers remain usable until the last close.
Read-only handles still deny writes, truncation and exclusive record locks after fork, duplication and exec.
The probe distinguishes `_exit(143)` from default `SIGTERM` termination, including through a direct Native exec.
It checks default, blocked, caught and ignored `SIGPIPE` on a pipe without readers.

The [session check](lifecycle/sdk_session.py) extracts the base into a temporary directory and adds a test-only Native module.
It checks the worker's own SID, elevation and integrity in both Fish and Bash.
It uses a temporary mount, a host sharing restriction and an independent byte lock.
It also checks the inherited directory, pipelines, redirection and exit status.
Both shells report `141 0` when `head` closes its input before `yes` finishes.
It leaves Windows file ACLs unchanged. The test module stays outside the release.

### Interactive Fish, Git and Zsh

Use a fresh `build/pooltest-*` installation with Git, Zsh, coreutils and Oh My Fish.
Keep the default theme and the initial shell profiles. Run each test on Windows.
The latency acceptance protocol is documented in
[performance-acceptance.md](../docs/performance-acceptance.md). `git gc` and
large-index commands are heavy correctness tests. Run them separately from
lightweight latency measurements and treat their durations as informational.

```cmd
python -B tests/lifecycle/fish_input.py build/pooltest-input
python -B tests/lifecycle/fish_input.py build/pooltest-input --paths 1
python -B tests/lifecycle/git_gc.py build/pooltest-input
python -B tests/lifecycle/git_gc.py build/pooltest-input --files 15000
python -B tests/lifecycle/zsh.py build/pooltest-input
```

The input test adds 15,000 files across a 300-entry PATH, including the host's absolute drive paths.
Use `--paths 1` to concentrate the files in one extra directory. Use `--files` to change the file count.
ConPTY sends `git gc` four times without Enter. It times cursor advances so grey suggestions cannot count as input.
It checks history acceptance, actual Tab completion and a custom Git command at the end of PATH.
The Fish profiler measures the first and second `$PATH/git-*` scans and explicit completion requests separately.

The Git test creates a separate disposable repository and runs garbage collection twice in Fish, then in Bash and Zsh.
It checks the pack, HEAD, clean status, full object integrity and leftover locks after every run.
These checks do not have a 50 ms target.
The release test also exercises Git's HTTP transport against a temporary loopback repository.

The Zsh test opens all three launchers. It checks the prompt, job control, keyboard shortcuts, Tab, history and Ctrl+C.
The split ZIP test also checks the missing-package message and the launcher after installing Zsh alone.

### Fish working directories and pool recovery

Use a disposable installation with Git, coreutils, the default OMF theme and the default home.
Close its shells first. The test temporarily replaces `etc/fstab` and stops its private daemon.
Run from a Visual Studio x64 developer prompt.

```cmd
cl /nologo /std:c17 /utf-8 /W4 /WX /MT /Isrc /Fo:build\cwd-paths.obj /Fe:build\cwd-paths.exe tests\lifecycle\cwd-paths.c
build\cwd-paths.exe
python -B tests/lifecycle/fish_cwd.py build/pooltest-cwd
```

This check runs the installed `bin/fish.exe` and its paired `bin/fish.nx.dll`.
Use `--rounds 500 --external E:\` for 1,000 switches to and from a second writable NTFS drive.
The test checks Git status, OMF output and relative reads with one and twelve custom mounts.
It also checks an image sharing violation and a daemon restart in a live Fish session.
Set `NIXSPAN_POOL_TRACE=1` before launching Fish to log failed stages, error codes and paths to stderr.
Review directory names before sharing diagnostics.

### Native runner

```powershell
.\build\runner.exe
.\build\nsh.exe --check
$LASTEXITCODE
```

The runner launches [fork.c](fork.c) and [check.c](check.c) as separate Native programs without nsh. The second command runs the same API checks inside nsh. A successful run returns zero.

The checks cover parent and child IDs, memory isolation after `fork()`, blocking and nonblocking waits, exit status, end of file, and errors for invalid descriptors and broken pipes. On platforms that deliver `SIGPIPE`, the standalone check ignores it within the test process so it can inspect `EPIPE`.

These are integration checks. A failed assertion reports the line number in `check.c`. A launcher or runtime error can also produce a nonzero exit code.

### Windows OpenSSH

Run the same checks from a standard user SSH session without a desktop login.
Check the session ID and run the benchmark to exercise shared memory in both launchers.

```powershell
(Get-Process -Id $PID).SessionId
.\build\runner.exe --bench
if ($LASTEXITCODE) { throw "Native benchmark failed" }
.\build\nsh.exe --check
if ($LASTEXITCODE) { throw "Shell API checks failed" }
```

For session 0, the Native child opens `\BaseNamedObjects\<name>`.
For desktop sessions, it opens `\Sessions\<id>\BaseNamedObjects\<name>`.
Both launchers still require medium integrity and a non-elevated token.

## Native runtime boundaries

Run these suites after a full build. Repeat with `build\clang\runner.exe` after `llvm.cmd all`.

```powershell
.\build\runner.exe --process-bench
.\build\runner.exe --fd-bench
.\build\runner.exe --libc-bench
.\build\runner.exe --io-bench
```

The [process checks](process-test.c) test command and environment packing before timing any launches.
Each list accepts up to 1,024 entries.
The quoted command fits 32,766 UTF-16 units plus a terminator.
The environment block fits 32,767 units including both final terminators.
The tests check exact fits, excess input, trailing backslash expansion and invalid UTF-8.
They use a missing image to distinguish successful packing from early rejection without starting another process.

The [libc checks](libc-test.c) use a protected page for bounded string reads and sentinel bytes around formatted output.
They also check arithmetic limits for array operations and stream transfers.
Raw C pointers still require valid caller-supplied lengths.

The Native stdio tests check full, line and unbuffered output, including small caller-owned buffers.
An injected writer interrupts a flush, accepts a prefix, then fails. Retrying must emit only the remaining bytes.
Each of 128 pipe cycles checks descriptors, Windows handles and heap allocations after successful or failed output.
Forked children check that normal exit flushes after callbacks and `_exit` skips pending output.
Flush shared streams before forking when both processes will use them, or before switching to raw descriptor I/O.

The [I/O checks](io-bench.c) measure a complete scan of 192 files and 256 buffered position queries.
They check long UTF-8 names, duplicate entries, concurrent directory streams, partial rewinds and early closes.
Each of 128 cycles checks the Windows handle count, open descriptor set and live Nixspan heap allocation count.
The process and shell benchmarks also compare these resources before and after their timed loops.
Sampling takes place outside the timing intervals.

The [LLVM build](../tools/llvm.sh) inspects each Native executable linked with the runtime.
It checks the x64 Native subsystem, imports, ASLR, high-entropy VA, NX, CFG, CET compatibility and security cookie metadata.
These checks run at build time. They cannot establish memory safety or confirm OS enforcement.

### Warm worker timing

Run the [execution benchmark](lifecycle/execution.c) in a non-elevated Windows PowerShell session.

```powershell
$env:NIXSPAN_EXEC_BENCH = '1'
try { .\llvm.cmd generic-warm } finally { Remove-Item Env:NIXSPAN_EXEC_BENCH }
```

Read the execution metrics in `build/performance.jsonl` after the standalone run.
Each workload gets 10 warm-ups and 99 measured rounds in rotating order.
Compare the median and P95 for each combination of `variables` and `work`.
The host measures prewarming separately. The dispatch interval includes binding, resume and waiting for exit.
The report separates prewarming from dispatch and exit.

The empty command checks the final variable in an environment of 8 or 128 entries.
The I/O command uses 128 entries and times 32 calls each to `stat` and `lstat` on one mounted text file.
Both columns report microseconds per call. The final column times one 1 KiB line from a pipe.
The empty command leaves all three I/O columns at zero.
These runs exclude shell startup, daemon requests and prompt rendering.
See the [Windows measurements](../docs/execution-performance.md) for the Git and standalone process comparisons.

## Native cross compiler

Run `llvm.cmd posix-sdk` to build and verify the complete private SDK on Windows.
Use the same x64 build tools as `llvm.cmd utils` and Python 3.12 on PATH.
The target compiles the launcher with Clang, checks the probe imports and runs all six probe checks.
Use `build/clang/sysroot/lib` for NIXSPAN_LIBDIR and the matching checkout for the headers.
Keep these development libraries on the build host. End users only need the packaged runtime and utilities.

Run `llvm.cmd package-runtime` after this check.
It builds the pool and worker in `build/clang/pool` and runs the daemon tests.
It also builds shell launchers in `build/clang/utility-shells`.
Fish requires both Windows libraries in `build/fish`. Bash needs a separate Native shell image.
Use `llvm.cmd pool-runtime` to rebuild just the daemon and worker against the existing SDK.

### Worker image release

Use an isolated Full installation on Windows. Keep other sessions out of the test directory.

```cmd
python -B tests/lifecycle/leases.py build/pooltest-full
```

The test keeps a shell open while another runs `rev` or `git hash-object --stdin`.
It checks both images while the command waits for input.
After exit, both files must allow an exclusive open. The probe never writes file data.
The release suite checks output, handle trends, private memory, worker reuse and shutdown.
For optional timing measurements, add `--rounds 24`. Pool status queries run outside the timed section.
Use `--rounds 24 --baseline` for older builds that release the pins on the periodic sweep.
The isolation check also runs concurrent Fish and Bash commands in separate directories.
Their input pipes, output files and environment variables must stay independent.

### Java and Maven on Windows

Use the same private installation to exercise a Windows JDK without a system installation.
Store these four original ZIPs in one directory on the builder.

- [Microsoft OpenJDK 25.0.5.1 for Windows x64](https://aka.ms/download-jdk/microsoft-jdk-25.0.5.1-1-windows-x64.zip)
- [Apache Maven 3.9.16 binaries](https://archive.apache.org/dist/maven/maven-3/3.9.16/binaries/apache-maven-3.9.16-bin.zip)
- [Maven Wrapper 3.3.4 script distribution](https://repo.maven.apache.org/maven2/org/apache/maven/wrapper/maven-wrapper-distribution/3.3.4/maven-wrapper-distribution-3.3.4-only-script.zip)
- [Maven Wrapper 3.3.4 source release](https://archive.apache.org/dist/maven/wrapper/maven-wrapper-3.3.4-source-release.zip)

```cmd
python -B tests/lifecycle/windows-exec.py build/pooltest-full --offline build/java-fixtures
```

The [fixture](lifecycle/java_fixture.py) checks all four hashes before extraction.
It verifies the released wrapper against the source template and stages a private Maven cache.
The wrapper runs offline with both shells. No global configuration is needed.
The test also accepts a JDK directory and trusted wrapper directory instead of `--offline` and its cache path.

The Java launcher can lose characters outside the Windows code page in command line arguments.
The test reports that limitation and compares each shell to a direct Windows launch.
It separately requires a Chinese environment value and UTF-8 output to survive unchanged.

### SDK export

Use `llvm.cmd cross-sdk` on the Windows build host with its installed x64 Visual Studio and Windows kits.
The [export step](../tools/cross/export.sh) collects the same nine compiler support objects as the Native utility link.
It deliberately excludes the general CRT symbol table. Missing POSIX calls must fail at link time.
The export currently expects MSVC 14.44 object names. A changed toolset may require a new list.
Keep the SDK private. Never add its libraries or the build directory to Git or a release.

Copy crt0.obj, libc.lib, ntdll.lib, support.lib and cross.sha256 from `build/clang/sysroot/lib` into a private host directory.
Use the matching checkout for the C headers. On Linux, make lld-link available on PATH.
The example uses Clang 11, LLVM 20 tools and the installed Rust toolchain's LLD.
Use Python 3.12 with Unicode 15.0.0 for the generated character tables.

```sh
export NIXSPAN_LIBDIR="$PWD/build/bash/sysroot/lib"
export NIXSPAN_CLANG=clang-11 AR=llvm-ar-20 DLLTOOL=llvm-dlltool-20 READOBJ=llvm-readobj-20
mkdir -p build/bash/bin
ln -s "$(rustc --print sysroot)/lib/rustlib/x86_64-unknown-linux-gnu/bin/rust-lld" build/bash/bin/lld-link
export PATH="$PWD/build/bash/bin:$PATH"
nice -n 10 taskset -c 0 bash tools/cross/bootstrap.sh
```

On Windows copy the generated probe.exe into an empty test directory under the checkout.
From that directory run the existing `build/clang/nsh.exe -c "./probe.exe"` by its absolute path.
The launcher's only job here is to start a Native executable. It does not run the target shell.
Check [the test](cross-sdk.c) and require six PASS lines and exit status zero.
The probe exercises real x64 jumps, masked signal delivery, error cases, time, snprintf truncation, fork and wait.
The [driver](../tools/cross/nixspan-cc) uses a 32-bit Unix wchar_t and a 32-bit Windows long.
It searches `include/posix/` before `include/libc/` and `include/` so the overlays can use `#include_next`.
It never searches the host's C headers.
The bootstrap builds `src/posix/*.c` into the target posix.lib.
The Native NTDLL jump functions are specific to Windows x64.

The [wide-character layer](../src/posix/utf8.c) starts in C and understands C.UTF-8 for character handling.
Other locale categories use the C conventions. Case conversion maps one scalar at a time.
Character widths cover CJK and combining marks. They do not predict full grapheme clusters.
The probe checks every valid scalar, split and invalid inputs, destination bounds and selected widths.

The [signal interface](../src/posix/signals.c) supports synchronous raises and pending signals in a single-threaded process.
A job-aware fork lets the child voluntarily raise SIGSTOP.
The parent observes the stop once with WUNTRACED. WNOHANG never reports it again before a resume.
SIGCONT uses private events for a reported, stopped child. The group form selects only eligible direct children.
A wait-only parent handle releases the child with ECHILD if the parent exits.
Other cross-process signals and a sigsuspend without deliverable signals return ENOTSUP.
This does not grant access to arbitrary Windows processes or provide asynchronous signal delivery.

The [checked string adapters](../src/posix/checked.c) retain object sizes known to Clang at the call site.
Five negative tests expect the child to abort before writing outside the destination.
Unknown-size destinations still require a valid caller-supplied allocation.
The formatter handles strings and integers. Unsupported conversions return an error.
The SDK rejects identity changes, mode changes and name-only temporary file requests.
It does not implement alarm delivery. Do not use TMOUT to enforce a timeout.
The terminal adapter supports a fixed set of editing keys and cooperative input interrupts in raw mode.

## GNU Bash

Use the [cross compiler](#native-cross-compiler) above and run the matching Windows probe first.
The [recipe](../ports/bash/5.3.20/build.sh) downloads missing files into `build/bash/upstream`.
It checks all 21 [pinned hashes](../ports/bash/5.3.20/upstream.sha256) and applies GNU patches 001 through 020 without fuzz.
It builds a fresh copy with upstream configure, Make, Readline, history and termcap.
[One path patch](../ports/bash/5.3.20/drive-root.patch) preserves Windows drive roots during command lookup and exec.
[Two object rules](../ports/bash/5.3.20/rules.mk) supply declarations and select the envp adapter.
Host GCC builds the generators. The target uses the private Native SDK and only imports NTDLL.
The recipe checks that the target linker refuses a duplicate getenv.
The verified target probes cover /dev paths, sigsetjmp, allocating getcwd and wait status layout.
Other cross checks use upstream defaults. They do not establish runtime support.

```sh
export RANLIB=llvm-ranlib-20 NM=llvm-nm-20 STRIP=llvm-strip-20
nice -n 10 taskset -c 0 bash ports/bash/5.3.20/build.sh
```

### Standalone console

Copy the resulting Native image into the same relative path on Windows.
In the non-elevated Windows build environment run the following commands.

```powershell
.\llvm.cmd sbase
.\llvm.cmd bash
$bash = (Resolve-Path .\build\clang\bash\bash.exe).Path
# Start in a new, empty directory owned by the testing user.
& $bash --version
& $bash -c 'echo hello | grep hello | cat'
& $bash -i
```

The outer bash.exe is the fixed console launcher. The interpreter is bin/bash.exe.
Only the named [sbase programs](../ports/sbase/0.1/build.sh) are staged alongside it.
The build runs [builtin](bash-core.bash) and [integration](bash-shell.bash) checks before installation.
The temporary bin contains a directory, a text file, a Win32 executable and a Native image with an invalid command name.
None can appear alongside grep in command completion. The installer excludes all four and verifies the final package hashes.
It verifies the SHA-256 of a 256 KiB binary stream through two Native cat processes.
The [installer](../ports/bash/5.3.20/publish.sh) checks the recipe's file list independently from the completion tests.
It rejects linked executables in both the staged and installed directories before comparing hashes.
Its optional client file list allows three Native adapters, two Nixspan client images and their license.
The default file list excludes all six. The [host checks](bash-publish.sh) use disposable fixtures and never start a shell image.
It skips identical packages. A changed build uses two same-volume directory renames.
On MSYS2, the build host calls [Directory.Move](https://learn.microsoft.com/en-us/dotnet/api/system.io.directory.move?view=netframework-4.8.1) through Windows PowerShell.
It retains the previous tree under `build/clang/bash.previous.*/package` and attempts rollback if the second rename fails.
The two renames leave a brief gap. Keep the destination idle and run one installer at a time.
Run `bash tests/bash-publish.sh` to check rejected entries, failed renames and complete replacements.
The build relocates the already executed interpreter and checks command discovery in both the parent and a forked subshell.
It also runs an external pipeline and a nested Bash before and after publication.
Use a fresh build location for a running shell. Never rebuild over its active installation.

The launcher accepts `-i`, `--version`, `-c command` or a single script path.
With no arguments it selects interactive mode. This requires a terminal on all three standard streams.
It uses `--noprofile --norc`, PATH=/bin, C.UTF-8 and a session HOME at the starting directory.
It avoids loading an existing inputrc or saving history. NO_COLOR and TERM=dumb disable automatic color.
Commands use the Native filesystem boundary. Entering the parent of the initial directory fails.
Bash cannot navigate all of /c like the separate Windows Rust Fish port.

Provide a Linux launcher that requests an SSH PTY and runs the outer bash.exe with `-i`.
Give each run a new, empty working directory. The optional pixel test uses the same packages as Fish.

```sh
nice -n 10 taskset -c 0 python3 -B tests/bash-terminal.py ./try-bash --pixels --observer ./connect
```

To check Native handle inheritance, run `llvm.cmd tty` with the matching runtime.
Use a separate launcher that copies only `build\clang\native\fd-test.exe` into each fresh directory before starting Bash.
Pass `--fd-test` to the reader test. Keep the test executable outside the installed command directory.
The [descriptor check](fd-test.c) verifies direct input, a duplicated fd, pipe input, /dev/null and FD_CLOEXEC across fork and exec.
It checks release on last close and rejects leaked interrupt or inheritable handles.

The [reader test](bash-terminal.py) checks actual Tab, history recall, UTF-8 erase, cd, pipelines and noclobber.
It registers a completion with `complete` and checks the expanded argument after pressing Tab.
It also types `gr<Tab>` and `/bin/gr<Tab>` after a pipe and checks the executed grep and its status.
Command discovery accepts /bin and /bin/ for listing. It never exposes an installation descriptor for openat.
Other Native programs receive no such directory through a normal launch.
Script tests cover arithmetic loops, array indexing, brace ranges, case conversion, extended patterns and regex captures.
They also cover directory stacks, `compgen` and `select` with a wide label.
The SDK computes `wcswidth` from Unicode scalar widths with bounds and overflow checks.
Combining characters can have zero width. This calculation does not model every terminal's emoji rendering.
It checks Ctrl+C during editing, nested shell command lookup and the Native boundary.
The [rendering test](terminal_display.py) checks the prompt, path, external ls and color reset under a private Xvfb display.
It also tests plain output with NO_COLOR, TERM=dumb and a pipe.
The recipe requires upstream jobs.c. The builtin check covers PIPESTATUS and the rightmost failure with pipefail.
The integration check uses Native executables and a background subshell with an explicit wait.
The optional observer is a second SSH entry for the same Windows account. Run against an otherwise idle test installation.
It checks the live sleep and cat, both exec wrappers, the original Bash PID and an independent tail heartbeat.
Ctrl+C should give both pipeline stages status 130. The same shell must accept the next command.
The test checks the heartbeat before and after the interrupt and checks observed process IDs after normal exit.
The cooked-input test requires both keyboard echo and program output before sending the next line.
In this mode Ctrl+D or Ctrl+Z followed by Enter means EOF. Both cat stages must exit normally.
Only one cooked read can be pending. A competing read returns EBUSY.
These checks do not establish general SIGINT traps, suspend, bg or fg support.

### Interpreter-only check

For a script-only check, copy `build/bash/bash.exe` and [bash-core.bash](bash-core.bash) into a new, empty test directory.
Use the absolute path to the existing Native launcher from that directory.
Run `nsh.exe -c "./bash.exe --noprofile --norc bash-core.bash"`.
Expect a noclobber denial, the Bash PASS line and exit 37.
This checks the actual Bash parser and builtin pipeline. It does not exercise the interactive reader.

## Compare platforms

Run each command separately outside the sandbox. WSL needs a non-root Linux account and GCC. MSYS2 needs the MSYS build of GCC. The [build script](compare.sh) uses the local MSYS SDK under `build/msys-sdk/usr` when present, then falls back to the system compiler if the local compiler is absent. Adjust the MSYS2 installation path if necessary.

```powershell
wsl.exe -e bash --noprofile --norc tests/compare.sh bench
.\build\runner.exe --bench
& 'C:\msys64\usr\bin\bash.exe' --noprofile --norc tests/compare.sh bench
```

Use `check` instead of `bench` for correctness checks alone on Linux or MSYS2. The script compiles fresh executables in a private directory under `/tmp` on Linux or `build/` on MSYS2 and prints the directory for inspection.

All three platforms compile the same [benchmark](bench.c). Each process alternates the order of two workloads, discards 10 warm-ups per workload and measures 99 rounds in microseconds.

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

The launcher reserves the four helper paths `./empty.exe`, `./true.exe`, `./send.exe`, and `./recv.exe`.
It locates them beside the Native core.
With `--fork`, a child starts the helper in a separate process and forwards its exit status.
Use `--path` to search an absolute directory under the working directory for other Native programs.

### Background jobs in nsh

Run these commands in one interactive `nsh` session with the sbase directory on its search path.

```sh
sleep 20 &
ps
kill -0 $!
kill $!
ps
```

The shell tracks at most two background commands. They inherit no file handles or terminal streams.
Pipes and redirects remain foreground-only.
The `ps` builtin shows the current shell and its tracked background jobs.
The `kill` builtin accepts a positive PID or `$!` for the most recently launched job.
It checks the original child handle and never opens arbitrary Windows processes by PID.
Use `-0` to check liveness.
Both `-TERM` and `-KILL` terminate immediately. There are no POSIX signal handlers yet.
Exiting the shell closes its Windows job and ends remaining children.

With `--verbose`, each command reports elapsed time and the session's peak committed memory in KiB.
The Windows job includes the Native shell and children. It excludes the broker.
The peak is cumulative across the session and does not measure resident RAM.

## Native Rust ABI checks

The [Native bindings](../src/rust/native-libc/lib.rs) use the SDK's 32-bit C long on both x64 targets.
The experimental Unix target still uses a 64-bit `core::ffi::c_long`.
Use the binding crate's types when calling the Native SDK.

On MINI Linux, use Rust 1.97.1 with matching rust-src. Choose one build method.

- `bash tests/rust-abi/build.sh` calls rustc directly.
- `bash tests/rust-abi/cargo.sh` runs Cargo with `-Zbuild-std=core,alloc` and requires the sysroot dependencies.

For Nixspan only, the Cargo wrapper omits the compiler-builtins feature that emits the Unix stack probe.
The MSVC archive provides exported arithmetic helpers. The Native linker supplies Windows stack probing.
The probe exercises a 32 KiB stack allocation and dynamic 128-bit division and remainder.

Copy these build artifacts to the same paths in the Windows VM.

- `build/rust-abi/x86_64-unknown-nixspan/probe.lib`
- `build/rust-abi/x86_64-pc-windows-msvc/probe.lib`
- `build/rust-abi/x86_64-pc-windows-msvc/libcompiler_builtins.rlib`

Run `llvm.cmd rust-abi` there with the POSIX SDK build prerequisites.
The command rebuilds the SDK, runs its C tests and checks the Rust declarations against the exported symbols.
The Native launcher runs each probe in a temporary directory.
Both probes use core and alloc. They test the SDK independently of Fish and Rust std.
The POSIX tests cover directory traversal, vectored I/O, signals, synchronization, TLS and connected stream sockets.
They check Native threads, repeated TLS destruction, UDP, multicast and socket options.
The authenticated worker checks its own executable path, FIFO transfer and session separation.

### Rust std on Nixspan

Run the ABI build above first. On MINI Linux, run `bash tests/rust-abi/cargo.sh std`.
The script checks the approved [dispatch patch](rust-abi/std/rust-1.97.1.patch) and applies it to a temporary Rust 1.97.1 sysroot.
The installed Rust sources stay unchanged. The private manifest maps libc to the Native bindings.
Only the probe opts into Rust's restricted standard library. The target uses abort-on-panic.

Copy these additional files into the Windows VM at the same paths.

- `build/rust-abi/std/main.obj`
- `build/rust-abi/std/stdprobe.lib`

Run `llvm.cmd rust-std` to execute the ABI suite and the Rust main program.
It checks arguments, executable paths, filesystem metadata, randomness, backtraces, thread names and child processes.
The test compares live Native allocations after each of 100 thread joins against the first join.
The x64 stack walker supports diagnostic backtraces. It does not implement exception propagation.

## Native Fish component checks

[Fish 4.9.3](../ports/fish/4.9.3/build.py) targets `x86_64-unknown-nixspan`.
The Linux build on MINI uses Rust 1.97.1, its matching sources and a verified offline Cargo cache.
It verifies the Fish archive, locked dependencies and approved patch IDs.
It checks each source file again after compilation.
The release controller transfers only the seven [linker and probe inputs](../tools/packages/rules.py) and their checksums.

Run `llvm.cmd fish-std` in the matching Windows build directory.
This checks the C SDK, thread primitives, both Rust ABI probes and the Unix standard library.
It links the interpreter as `fish.nx.dll` and pairs it with `fish.exe`.
The older component probes used separate Windows adapters. Use the paired launcher for all shell checks.

Run `llvm.cmd tty` for standalone terminal checks.
Set `$bin` to the absolute path of `build/clang/utils` in PowerShell.

### Foreground console checks

Use a real Windows console or an SSH session with a PTY.
Run the interactive launcher from the same PowerShell session as the component checks.

```powershell
.\build\clang\nsh.exe --path $bin
```

Run `tty-run cat` and type a UTF-8 line.
Press Ctrl+Z and Enter on an empty line for EOF.
Use the [paired Fish tests](#fish-shell-checks) for interpreter-specific input and process control.

The [broker](nsh/broker.c) creates a fresh section, two events and a mutex for each foreground command.
The [Native implementation](../src/tty.c) reads a line of up to 4095 UTF-8 bytes plus LF.
It writes UTF-8 directly to the console and queries the visible window on each size request.
Use complete UTF-8 sequences in writes. Pixel sizes are unknown and return zero.
The command requires console input, output and error handles.
Ordinary commands keep their existing capture pipes.
The launcher rejects background jobs, redirection, pipelines and command lists on a `tty-run` line.
The broker temporarily disables processed console input during a line read and restores the saved mode afterwards.
Ctrl+C interrupts that read with EINTR. This does not deliver SIGINT to a process group.
The probe exercises console I/O only. Fish's interactive reader and job control still need separate validation.

### Noncanonical input

Run `tty-run tty-test raw` from the same console.
Type `a<U+9999>`, Up and Ctrl+C before pressing Enter.
Expect immediate bytes `61 e9 a6 99 1b 5b 41 03` without console echo.
Enter emits `0d` and restores line mode.
Run `tty-run tty-test abandon` to exit with status 17 while still in raw mode.
The broker must restore echo and line editing for the next command.

The [termios subset](../include/termios.h) supports two input modes and synchronous output.
Use tcgetattr and clear ICANON, ECHO and ICRNL with VMIN=1 and VTIME=0 for raw input.
TCSANOW and TCSADRAIN apply those modes. Unsupported settings return EINVAL.
Raw Ctrl+C delivers byte 3. No signal handler or process group is involved.

### Native descriptor readiness

Run these commands from the interactive test shell.

```sh
tty-test poll
tty-run tty-test poll-raw
```

The C test checks timeout, duplicate descriptors, invalid inputs and the last writer closing.
For poll-raw, type `A<U+9999>😀` and Enter. Expect `41 e9 a6 99 f0 9f 98 80 0d`.
Each raw read checks readiness first, including buffered UTF-8 continuation bytes.
FIONREAD returns the length of the next scalar or its remaining bytes. Cooked mode returns ENOTSUP.
Use `llvm.cmd tty` to build the standalone Native test without the Rust fixture.

The Native [poll subset](../include/poll.h) handles POLLIN on readable files, pipe readers and foreground raw input.
Pipe checks query [FilePipeLocalInformation](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-fscc/de9abdc7-b974-4ec3-a4dc-42853777f412).
The console broker peeks at up to 64 input records without consuming them.
It rejects ambiguous full queues and malformed surrogate pairs.
Finite waits use a monotonic clock with increasing sleeps capped at 16 ms.
Local pipe notifications and raw console input wake waiting threads. Cross-process checks retain a bounded timeout.

### Terminal descriptor inheritance

Run these [SDK checks](tty-test.c) in the same interactive session.

```sh
tty-run tty-test handoff
tty-run tty-test contention
tty-run tty-test pipeline
tty-run tty-test groups
```

Type `ABC` and Enter at the handoff prompt.
The parent reads A, its forked child reads B, and the exec target reads C and LF.
The target checks inherited raw mode, stdout redirection, descriptor 9 and FD_CLOEXEC on descriptor 10.
The parent verifies pipe contents, EOF and exit status 37 before restoring line mode.
Expect `handoff OK` and a final status of zero.

The contention test runs 64 mode queries and 64 size queries across two processes.
Expect `shared tty OK`.
The pipeline test launches Native sbase echo and grep from C using fork, dup2, execvp and waitpid.
Expect `<U+9999 U+6E2F> fish` and `pipeline OK`.

Expect `groups OK` from the process group check.
The child creates its group and checks that background reads fail with EIO.
It cannot take the foreground with tcsetpgrp.
The parent hands off the terminal and verifies group inheritance across exec.
It then reaps the child and reclaims the terminal.
Each tty-run session tracks up to 16 live or unreaped processes, including exec wrappers.
The session table coordinates cooperating clients. It provides no security boundary between them.
Without a terminal, a standalone Native invocation starts its own logical group.
Its fork children inherit that group. Queries outside the current process and its direct clones return ENOSYS.
Changing process groups without a terminal session remains unsupported.
The runtime does not deliver SIGTTIN or SIGTTOU.

The tty-run terminal serializes requests, including blocking reads.
Another process cannot write to that terminal until a pending read completes.
The standalone Bash launcher has a separate cooked-input path.
Each command receives a separate channel. Rebuild the launcher and all Native terminal clients together after protocol changes.
These checks do not cover Fish pipelines, signals to foreground groups or background job isolation.

## Fish shell checks

Use an isolated copy of the installation with its default home directory.
The [installed shell test](lifecycle/native_fish.py) checks the launcher, module, command lookup and nested sessions.
It checks both spawn modes, pipelines, scripts and redirections.
It temporarily moves the module to test missing and mismatched pairs.
Run this check only in a disposable directory directly under `build`.

```cmd
python -B tests/lifecycle/native_fish.py build/pooltest-fish
```

The release gate runs the same checks before promoting the candidate.
The [session test](lifecycle/fish_sessions.py) also exercises undo, redo, history, exported variables and concurrent jobs.
It interrupts one launcher and one interpreter separately.
It verifies that the original pool and the other nine shells remain usable.

The [interactive test](lifecycle/release_gate.py) measures the visible prompt under ConPTY.
It keeps the OMF left and right prompts, autosuggestions and Git indicators enabled.
It records each transition and tracks memory and handle counts across 99 measured round trips after ten warm-ups.
It measures key echoes with 100, 300 and 600 PATH entries. Git maintenance runs separately.

### Packaged shells over SSH

The [Linux test launcher](ssh-terminal.py) accepts the absolute path of an existing SSH wrapper for one Windows account.
The wrapper must forward `-t` and one command to a Windows SSH session using cmd.exe.
Use a trusted, idle test checkout on a local drive. Supply its root in Unix spelling with simple ASCII directory names.
For the lightweight Fish profile, stage a disposable installation under `build/pooltest-fish` with [stage-unix.ps1](../tools/stage-unix.ps1).
Each invocation creates a fresh `ns-pty-*` directory there and leaves its test files for inspection.
Fish gets a private HOME and a working directory named `<U+9999 U+6E2F> git`.
Use a running guest. The launcher leaves login settings alone and opens no desktop window.

```sh
export NIXSPAN_TEST_CONNECT="$PWD/connect"
export NIXSPAN_TEST_ROOT=/c/Users/test/build-root
export NIXSPAN_TEST_SESSION=fish
launch=./tests/ssh-terminal.py
nice -n 10 taskset -c 0 python3 -B tests/fish-terminal.py "$launch" --observer "$NIXSPAN_TEST_CONNECT"
nice -n 10 taskset -c 0 python3 -B tests/fish-display.py "$launch" --packaged --pixels

# After staging MinGit
export NIXSPAN_TEST_SESSION=fish-git
nice -n 10 taskset -c 0 python3 -B tests/fish-terminal.py "$launch" --light --observer "$NIXSPAN_TEST_CONNECT"

# After building Bash and the Native descriptor tests
export NIXSPAN_TEST_SESSION=bash
nice -n 10 taskset -c 0 python3 -B tests/bash-terminal.py "$launch" --pixels --observer "$NIXSPAN_TEST_CONNECT"
export NIXSPAN_TEST_SESSION=bash-fd
nice -n 10 taskset -c 0 python3 -B tests/bash-terminal.py "$launch" --fd-test --observer "$NIXSPAN_TEST_CONNECT"
```

## Interactive color and drive completion

Launch Fish directly with its [session profile](../ports/fish/4.9.3/session.fish).
A Windows batch wrapper can ask to terminate the batch after a foreground Ctrl+C.
The flags select a private session with no startup files. Up-arrow recall lasts for the session.
The command uses the caller's current directory, PATH=/bin and LANG=C.UTF-8. It preserves an existing TERM.
The profile finds the installed scripts through `status fish-path`. No working-directory script supplies the prompt.

```powershell
$fishSession = (Resolve-Path .\build\pooltest-fish\bin\fish.exe).Path
# Enter the desired work directory here.
& $fishSession -N -P -i -C 'source /usr/share/nixspan/session.fish'
```

Automatic Git lookup defaults to off in this entry point.
After [staging MinGit](#windows-clients-and-oh-my-fish), enable it with `set -g NIXSPAN_GIT_PROMPT 1` inside Fish.
Use `set -g NIXSPAN_GIT_PROMPT 0` before entering an untrusted repository.
The setting controls prompt redraws. An explicit `git` command works independently.
Setting NIXSPAN_GIT_PROMPT=1 before launch opts in at the first prompt.
Sourcing prompt.fish directly opts in if the variable is missing. Erasing it afterward turns off Git lookup.

The development scripts live under `/usr/share/nixspan`. The settings affect only the current Fish session.
The [interactive profile](../ports/fish/4.9.3/interactive.fish) supplies missing colors for the reader and pager.
It enables CLICOLOR when unset. Existing color settings take precedence.
No universal variables, user configuration files or upstream Fish sources change.
The [lightweight prompt](../ports/fish/4.9.3/prompt.fish) is optional. Source the profile before OMF to use another theme.
Use a nonempty NO_COLOR or TERM=dumb before startup to skip the color defaults.

On Linux, supply a launcher that uses a fresh SSH PTY, empty cwd and isolated HOME for each call.
The fixture needs a drive path on /c and permission to enter /c/Users.
Run with Python 3.11+. The optional pixel check uses Xvfb, xauth, xterm, xdotool, DejaVu Sans Mono and Pillow with XCB.

```sh
nice -n 10 taskset -c 0 python3 -B tests/fish-display.py ./try-fish-style --pixels
python3 -B tests/fish-terminal.py ./try-fish-style --light --observer ./connect
```

[fish-display.py](fish-display.py) types Tab after `cd /c/`, checks the Users candidate, completes and enters it.
It also completes two synthetic paths containing spaces, including a Traditional Chinese name.
It checks the destination, the Native parent restriction and the bytes in a pipe and a redirected file.
The pixel test starts a second session inside a private X server.
It checks the rendered prompt, syntax, Native directory name, color reset and plain output in xterm.
It never sends keys to the desktop.

Use `--packaged` with the [SSH test launcher](ssh-terminal.py) in its default Fish mode.
Windows OpenSSH can return zero for a nonzero PTY exit. The parent checks the Fish exit code before SSH closes.
For `--light`, use the fish-git mode. The test toggles the branch display in a real repository.

## Cross-build the network clients

Run `llvm.cmd network-clients` on MINI.
The [recipe](../tools/network-clients.sh) builds separate Nixspan TCP and Telnet executables.
It checks PE protections and rejects server and command execution imports.
The [loopback test](lifecycle/clients.py) checks negotiation, Ctrl+C delivery and orderly disconnect.
Press Ctrl+] and enter `quit` to close a session.

The [standalone check](telnet-pipe.py) requires Python 3 and a local loopback connection.
It waits for the banner before closing the socket, checks the exact response and tests an early reader exit.
Use an isolated Wine prefix on Linux. On Windows omit the Wine option.

```sh
nice -n 10 taskset -c 0 python3 -B tests/telnet-pipe.py build/clang/ports/telnet.exe --wine wine64
```

The [nc check](nc-loopback.py) verifies a refused connection and a binary exchange on IPv4 loopback.
The peer waits for EOF before sending a different reply. Both directions include every byte value.
Use a regular input file for this check. Wine can reject `PeekNamedPipe` on inherited Linux pipes.
This test checks half-close and redirected output. Use Windows for the shell pipeline checks.

```sh
nice -n 10 taskset -c 0 python3 -B tests/nc-loopback.py build/clang/ports/nc.exe --wine wine64
```

### Fish client lookup

Use a disposable installation containing the Fish, nc and telnet packages.
The [lookup check](fish-client-lookup.py) creates an isolated copy with one Fish launcher and its verified interpreter.
It tests the clients individually, together and absent.
Each test checks Fish lookup and completion in a directory with spaces and Unicode characters.
The check never opens a network connection.

```powershell
python -B tests/fish-client-lookup.py build/pooltest-fish/bin/fish.exe build/pooltest-fish/ports
```

On Linux add `--wine wine64` with an isolated prefix. Discovery alone does not verify process launch.

### Interactive client checks

**Windows verification is incomplete.** Fish passed the nc, direct Telnet and curl checks on Windows.
The previous Telnet build delayed its banner through Native cat until EOF.
The fix passed standalone Wine checks. The updated Fish pipeline and early reader exit still need Windows testing.

Use the [SSH test launcher](ssh-terminal.py) with the staged clients and a private test root.
Set `NIXSPAN_TEST_CONNECT` and `NIXSPAN_TEST_ROOT` as in the [terminal instructions](#packaged-shells-over-ssh).

```sh
NIXSPAN_TEST_SESSION=fish nice -n 10 taskset -c 0 python3 -B tests/fish-clients.py ./tests/ssh-terminal.py --observer "$NIXSPAN_TEST_CONNECT"
```

The [PTY check](fish-clients.py) creates temporary loopback peers on the same guest with Windows PowerShell.
It checks binary data and half-close with `cat | nc | cmp`.
Telnet must show the peer's banner before receiving keyboard input, both directly and through Native cat.
It also pipes Windows curl through Native cat and grep for HTTP 200 and 404 responses.
Ctrl+C must close the connection and preserve the original Fish process. Each peer accepts one local connection.
Use Telnet only for non-sensitive test data. These clients do not provide transport encryption.

### Bash client package

**Windows verification is pending.** The optional package still needs a Windows build and a fresh target probe.
Wine returned 77 for broker admission. The nc, Telnet, curl and Ctrl+C checks remain unverified in Bash.

Use the current Native SDK to build [GNU Bash](#gnu-bash), including the target probe.
An older interpreter cannot transfer the client session address.
The Bash client build compiles both clients from source.
Use the system curl installation. The launcher checks the system directory and file owner.

```powershell
.\llvm.cmd bash-clients
if ($LASTEXITCODE) { throw "Client package checks failed" }
.\build\clang\bash-clients\bash.exe -i
```

The [broker checks](client-gates.c) verify the Native image type, packet length limits, command binding and stream directions.
The tests also try an unrelated process, a wrong image name and a non-Native adapter.
These checks require a non-elevated Windows token at medium integrity. Status 77 leaves admission checks unverified.
The [offline test](bash-client-core.bash) checks command lookup, disabled options, binary file transfers and nested Bash.
The package keeps the three Native adapters under `bin` and both Nixspan clients under `ports`.
The default `llvm.cmd bash` package lives separately. It still excludes Windows clients.

Use the [SSH test launcher](#packaged-shells-over-ssh) on Linux with the same two environment variables as Fish.

```sh
NIXSPAN_TEST_SESSION=bash-clients nice -n 10 taskset -c 0 python3 -B tests/bash-clients.py ./tests/ssh-terminal.py --observer "$NIXSPAN_TEST_CONNECT"
```

The [interactive check](bash-clients.py) requires Readline and uses the same loopback peers as Fish.
It checks the working directory, pipeline statuses and shell PID after Ctrl+C.

## Windows curl pipelines

With the Windows system curl installed, run this after `llvm.cmd fish-shell`.
The [Fish check](fish-curl.fish) works independently of Git and Oh My Fish.
The [launcher check](client-images.c) first accepts a private, single-link console executable.
It rejects identical copies named curl.exe and SSH.EXE outside System32, then rejects a hard-linked control image.

```powershell
.\llvm.cmd fish-curl
```

Fish resolves `/bin/curl` to System32's curl.exe. The test places conflicting names in the working directory first.
It disables curl's configuration with `-q` and limits transfers to local file URLs.
It checks UTF-8 through Native cat and grep, compares binary hashes and verifies each stage's exit status.
Windows curl follows the caller's Windows permissions and accepts Windows filenames for its own file options.
Use Fish pipes and redirection for Unix paths. This check requires no external network.

## Windows clients and Oh My Fish

After building Fish, stage optional packages in a **new** directory on the build host.
The [recipe](../ports/fish/4.9.3/interop.py) requires Python 3.11 or later and curl.
It verifies the pinned MinGit, Oh My Fish and default theme archives with SHA-256.
It materializes the five package aliases from the verified Oh My Fish archive.
The recipe leaves upstream OMF sources unchanged.
Use `NIXSPAN_TEST_PREFIX` to select a disposable installation for the paired launcher.
Use `--offline` to reuse cached archives under build/interop.

```sh
nice -n 10 taskset -c 0 python3 ports/fish/4.9.3/interop.py build/interop/stage
```

Copy the resulting git and omf directories under `build\clang\interop` on Windows.
Keep the MinGit directory layout intact. MinGit includes its own helper programs.
The Fish executable and the Native utilities do not import the MSYS2 runtime.
From an ordinary Windows session with the original build PATH, run the [scripted test](fish-interop.fish).

```powershell
.\llvm.cmd fish-interop
if ($LASTEXITCODE) { throw "Fish client checks failed" }
```

This test creates a disposable repository with spaces and Traditional Chinese characters.
It checks conflicting cwd names, Git directory options, literal messages, quotes, trailing backslashes and exit codes.
An 8192-line pipeline sends data from Fish through Git to Native wc.
The optional, system-provided Windows OpenSSH client reports its version and resolves a temporary configuration using `ssh -G`.
No connection is made. Missing SSH support prints a skip. No server is required.
The default theme reports the branch and changes to tracked files. Its right prompt displays the time.
Verify the OMF package path, command lookup and CLI as well as the visible theme.
The staged archive has no Git metadata, so the CLI reports “Oh My Fish version unknown”.

For an interactive check, use a fresh terminal with TERM and LANG as above.
Set PATH to /bin, HOME to a private Unix drive path, and OMF_PATH to the staged omf directory in Unix spelling.
Create `$HOME/.config/omf` and set OMF_CONFIG to that path.
Set GIT_CONFIG_NOSYSTEM=1, GIT_CONFIG_GLOBAL=NUL and GIT_TERMINAL_PROMPT=0 for this isolated test.
Start the installed executable in an empty directory named `<U+9999 U+6E2F> git` outside any repository.

```powershell
& $fishExe -N -P -i -C 'set -g fish_function_path $HOME/.config/fish/functions $fish_function_path; source $OMF_PATH/init.fish'
```

On Linux, supply an SSH launcher which sets these variables and creates a new fixture for each run.

```sh
python3 tests/fish-terminal.py ./try-fish-omf --omf --observer ./connect
```

The PTY test verifies the theme source, editing, in-session recall, file completion and clean and dirty prompts.
The observer checks the PIDs of Fish, Native sleep and Git during `sleep 90 | git check-ignore --stdin`.
The test sends Ctrl+C, expects status 130 for both stages, and checks that the same shell still accepts commands.
Run it separately from the Native heartbeat test above.

### Lightweight Git prompt

Source [prompt.fish](../ports/fish/4.9.3/prompt.fish) in an isolated Fish session to try the optional prompt.
The file changes only the current session. It uses Fish builtins outside a Git working tree.
Inside a working tree it reads one Git status stream. It shows the branch, tracked changes and upstream divergence.
A detached HEAD shows eight hexadecimal digits. Changes inside submodules and untracked files are excluded.
It does not retain the list of changes or cache status across commands.
It checks local .git markers and explicit GIT_DIR. Bare repositories without either marker are outside this check.
To exercise the prompt through SSH, start the same empty fixture with `-C 'source $NIXSPAN_PROMPT'`.
Point NIXSPAN_PROMPT at the script using a Unix drive path.
Run `python3 tests/fish-terminal.py ./try-fish-light --light --observer ./connect`.
Use trusted repositories. The prompt disables Git's filesystem monitor and optional index writes.
This does not sandbox Git or its configured filters.

### Paired Fish measurements

Use the same ordinary Windows session, Git image, private HOME, OMF tree and working tree for both shells.
Run `llvm.cmd fish-interop` first. This checks the full OMF package load and lightweight prompt.
The [recipe](../ports/fish/4.9.3/benchmark.sh) runs the MSYS2 reference with the installed MSYS2 runtime.
It extracts the verified MSYS2 Fish 4.9.3-1 executable and PCRE2-32 DLL into a fresh temporary directory.
The system MSYS2 installation remains unchanged. Cache both package archives under build/upstream for offline use.
The recipe checks the pinned SHA-256 values before extraction.
Keep other builds idle during the measurement. Use one CPU at low priority for all runs.

Run `./test.sh --report` on the controller.
The runner captures 10 warm-ups and 99 measured sessions per configuration.
Each measured session contributes one sample per phase.
Historical tables retain their original sample counts.

The [driver](fish-bench.c) measures the time from CreateProcessW to the end of Fish's OSC 133 prompt.
It uses a fresh 160 by 32 Windows pseudoconsole for each process.
First prompt means a new process. It excludes SSH connection setup and pseudoconsole creation.
The test leaves the operating system file cache intact. It does not measure cold boot.
Both shells use -N -P -i with the same theme. SSH identity display is disabled for both.
The driver checks terminal descriptors, prompt source, Fish version and Git resolution.
It checks the expected branch and change indicator on every measured redraw.
Each pair alternates launch order across rounds. Each session uses a 101-file fixture.
One unmeasured `true` warms each directory state. Later samples include sending `true` through ConPTY and repainting the prompt.
Working set and private committed memory come from the test job after 200 ms of inactivity.
The totals include the console and any surviving child helpers. They exclude the measurement driver.
Summed working sets can count shared pages twice.
The [summary](fish-bench.py) validates pairs and records mean, median, low, high, P90, P95 and P99.

#### Windows VM sample, 2026-12-19

This sample uses a non-elevated Windows 11 session, one CPU and low priority.
Both shells use Git for Windows 2.56.1.windows.2, Fish 4.9.3 and the same 101-file checkout.
The MSYS2 reference uses the existing 3.6.12-1 runtime. Both use the corrected OMF package loader.
The Nixspan binary comes from aab7298. Its SHA-256 starts with 93fae8fdca0d845a.
The Git binary's SHA-256 starts with e7a4965b06aa75ac.
These are private sessions with a controlled configuration. Individual user plugins can change the results.

Times show P50 / P95 in milliseconds. First uses 21 new processes per row.
Each later column uses 63 prompt redraws per row.

| Prompt | Fish build | First | Plain | Clean | Dirty |
| --- | --- | ---: | ---: | ---: | ---: |
| OMF default | Nixspan | 116.88 / 120.56 | 35.03 / 38.81 | 92.07 / 111.79 | 73.85 / 78.39 |
| OMF default | MSYS2 | 400.49 / 488.40 | 258.92 / 335.67 | 774.18 / 860.30 | 640.53 / 742.54 |
| Lightweight | Nixspan | 48.87 / 53.78 | 17.62 / 18.33 | 48.88 / 51.38 | 48.83 / 51.57 |
| Lightweight | MSYS2 | 125.31 / 206.36 | 90.33 / 111.03 | 188.76 / 265.50 | 268.78 / 329.61 |

Idle memory shows P50 / P95 in MiB across 21 clean working tree samples.
Each session had one Fish process and one conhost at sample time.

| Prompt | Fish build | Fish working set | Fish private | Total working set | Total private |
| --- | --- | ---: | ---: | ---: | ---: |
| OMF default | Nixspan | 9.44 / 9.47 | 2.62 / 2.66 | 16.46 / 16.48 | 3.91 / 3.94 |
| OMF default | MSYS2 | 14.12 / 14.14 | 9.05 / 9.08 | 21.13 / 21.16 | 10.39 / 10.43 |
| Lightweight | Nixspan | 8.97 / 9.03 | 2.07 / 2.11 | 15.98 / 16.04 | 3.36 / 3.39 |
| Lightweight | MSYS2 | 14.60 / 14.61 | 9.77 / 9.78 | 21.60 / 21.61 | 11.11 / 11.13 |

## GNU Awk

The [MINI recipe](../ports/gawk/5.3.2/build.sh) builds one Native pair from GNU Awk.
The release checks install `awk` through pacman and verify that gawk owns both commands.
The upgrade test rejects leftover console images or a legacy awk package.
The [shell suite](lifecycle/gawk.py) runs GNU extensions and upstream cases in Fish, Bash and Zsh.
The [Fish checks](awk.fish) cover Unicode, CSV, binary input, long records, mounted parent paths and hard-link protection.

## Upstream sbase checks

Use the MSVC launchers and the MSYS2 host under `C:\msys64`.
The full MSVC build also supplies both launchers. The `libc` target omits `nsh.exe`.
Run the bootstrap once per build directory, or reuse an existing LLVM host directory.
Set `NIXSPAN_LLVM_HOST` to its project-relative path with forward slashes to skip the bootstrap step.

```powershell
.\build.cmd launchers
.\llvm.cmd bootstrap
.\llvm.cmd sbase
```

The [sbase build](../ports/sbase/0.1/build.sh) downloads [sbase 0.1](https://dl.suckless.org/sbase/) on first use.
For offline builds, cache these files under `build/upstream` after bootstrapping LLVM.

- `sbase-0.1.tar.gz`
- `make-4.4.1-3-x86_64.pkg.tar.zst`
- `patch-2.8.1-1-x86_64.pkg.tar.zst`

The build verifies SHA-256 before extraction.
The [host recipe](../tools/host/make-patch.sh) extracts Make and Patch in a temporary directory without installing system packages.
The [target recipe](../ports/sbase/0.1/nixspan.mk) includes the original Makefile, which reads upstream config.mk.
GNU Make builds the selected objects, libutf.a and libutil.a with one job.
Nixspan links each Native PE with its own startup object and SDK using LLD.
The build selects these commands instead of invoking the upstream all target.

| Group | Programs |
| --- | --- |
| Process and environment | `true`, `false`, `printenv`, `sleep`, `uname`, `date`, `hostname`, `whoami` |
| Text and streams | `echo`, `cat`, `wc`, `head`, `tail`, `rev`, `uniq`, `grep`, `sed` |
| Sorting and fields | `sort`, `tsort`, `comm`, `join`, `cut`, `paste` |
| Conversion and comparison | `tr`, `fold`, `expand`, `unexpand`, `strings`, `split`, `cmp`, `pathchk` |
| Paths and files | `pwd`, `basename`, `dirname`, `cp`, `mv`, `touch`, `unlink`, `rmdir`, `find`, `mkdir`, `ls`, `rm` |

`uname` reads the Windows release and build from RtlGetVersion. It displays COMPUTERNAME or the placeholder `unknown`.
The extracted reference tree stays unchanged. Each build unpacks a clean working copy and applies versioned patches with zero fuzz.
The [Win64 ls patch](../ports/sbase/0.1/ls-win64.patch) preserves 64-bit inode and size output.
It compares sizes and timestamps without narrowing their differences to int.
The [ls metadata patch](../ports/sbase/0.1/ls-metadata.patch) initializes each entry and continues after individual metadata failures.
It reports each failed lookup on stderr, prints unknown fields as `?` for enumerated names and returns nonzero.
Explicit failed operands produce diagnostics only. Other valid operands still appear.
The [ls color patch](../ports/sbase/0.1/ls-color.patch) applies fixed ANSI colors to directory and known link names.
It requires terminal stdout, CLICOLOR=1 and a nonempty TERM other than dumb. Nonempty NO_COLOR disables it.
Plain listings use d_type from directory enumeration without extra per-entry metadata requests.
Reparse points and non-directory system files remain DT_UNKNOWN until an explicit metadata lookup.
The hint never authorizes access. Long listings keep the existing lstat checks.
The [sed patch](../ports/sbase/0.1/sed-bounds.patch) bounds counted Rune copies and allocation growth.
It avoids invalid pointer arithmetic during program resizing and substitution of an unmatched group.
The [date patch](../ports/sbase/0.1/date-format.patch) rejects unsupported and oversized output formats.
The [hostname patch](../ports/sbase/0.1/hostname-short.patch) implements the short name option used by Oh My Fish.
All other command sources remain unchanged. Compile-time symbol overrides are listed in the target recipe.
The [SDK allocator](../src/heap.c) supplies checked `reallocarray` on Win64.
The [sbase helpers](../ports/sbase/0.1/util-nt.c) supply its error wrappers, human-readable sizes and an explicit failure for Unix modes.
The [rm adapter](../ports/sbase/0.1/rm-nt.c) validates every operand before calling upstream main.
The [ls adapter](../ports/sbase/0.1/ls-nt.c) bounds recursive descent.
It uses `nixspan_cwd_is_root()` to omit only the confined root's implicit `..` during directory enumeration.
Explicit parent lookups, metadata failures and directory read errors remain visible.
The build checks the linker maps and requires each utility to import only `ntdll.dll`.
The regular `llvm.cmd all` target skips sbase.

### Temporary POSIX identity

The [identity stub](../src/identity.c) reports a single synthetic user and group named `nixspan` with ID 65534.
The SDK uses this placeholder for both process identity and file metadata. It does not map Windows account ownership.
Never authorize operations with these values. Windows checks access with the actual token and ACLs.
The Native C runtime starts with a process-local `umask` of 0077. Fork copies the mask.
Masking owner write makes newly created regular files read-only in `open` and `openat`.
The mask never rewrites an existing file, directory permissions or Windows ACLs.
Other bits support application mode calculations only. This mask cannot provide confidentiality.

### Prompt utilities

The Native `whoami` command shows the synthetic user. It does not identify the Windows account.
`hostname` and `hostname -s` use the exported COMPUTERNAME for display, falling back to `unknown` when absent.
Native `date` uses UTC. Check `date -d 0 '+%F %T %z %s'` for `1970-01-01 00:00:00 +0000 0`.
The [calendar](../src/calendar.c) supports a subset of strftime conversions, including the default date and prompt formats.
Attempts to change the hostname or clock fail with `ENOTSUP`.

### Native find

`find` requires a starting path. Try `find . -type f -name '*.c' | sort` inside nsh.
The [matcher](../src/fnmatch.c) consumes UTF-8 characters for `?` and bracket ranges.
Named character classes use ASCII. The matcher accepts `FNM_PATHNAME`, `FNM_PERIOD`, `FNM_NOESCAPE` and `FNM_CASEFOLD`.
With `FNM_PATHNAME`, only a literal slash can match a path separator.
Matching uses constant auxiliary space and an iterative retry at the latest star.
The [find adapter](../ports/sbase/0.1/find-nt.c) limits recursion to 64 open directories.
Traversal errors stop the search with a nonzero status. User and group predicates see the synthetic identity.
The mode predicate reports an error.
The build redirects directory calls and warning handling at compile time. It leaves `find.c` intact.

### Native grep

Try `find . -type f | grep -E '\.(c|h)$'` in nsh.
The [regex implementation](../src/regex.c) supports boolean BRE and ERE searches, UTF-8 characters, anchors, grouping and bounded repetition.
Case folding, named classes and word boundaries use ASCII.
Pattern backreferences are unsupported. Use `grep -F` for literal patterns.
The compiler accepts at most 4,096 pattern bytes, 32 nested groups, 255 repetitions per interval and 2,048 instructions.
It checks jump targets before execution. Boolean matching reuses two state lists and never recurses.
Each compiled expression owns its scratch space for single-threaded use.
The [stream layer](../src/stream.c) provides read-only `fmemopen` and allocates an 8 KiB input buffer on demand for read-only `getline`.

### Native sed

Try `printf '\u9999\u6e2f 123\n' | sed -En 's/^(.+) ([0-9]+)$/\2-\1/p' | grep \u9999\u6e2f` in Fish.
Expect `123-<U+9999 U+6E2F>` with three zero statuses.
The SDK supplies one byte of `ungetc` pushback, including read-only memory streams.
The regex engine returns byte offsets for the leftmost longest match and up to 32 capture groups.
An unmatched capture has offsets of -1. Substitution references like `\1` select captured text.
The iterative matcher visits alternatives in source order and tries greedy repetitions first.
Ambiguous nested submatches may differ from other POSIX implementations.
The capture engine bounds its scratch space at compile time. Boolean searches with `REG_NOSUB` skip it.
The [libc tests](libc-test.c) check UTF-8 offsets, anchors, optional groups, empty repetitions and stream positioning.
The integration suite exercises addresses, script files, transliteration, substitutions, pipes and invalid regex diagnostics.

### Integration tests

The [integration tests](sbase.sh) check exit codes, output, diagnostics, UTF-8 word counts, pipes and redirection.
They compare a binary copy across multiple reads.
Use the explicit executable names for `echo.exe`, `true.exe`, `false.exe` and `pwd.exe` to bypass shell builtins.

```powershell
$bin = (Resolve-Path .\build\clang\sbase).Path
.\build\clang\nsh.exe --path $bin -c 'echo.exe Hello Nixspan | cat'
.\build\clang\nsh.exe --path $bin -c 'echo.exe Hello Nixspan | wc'
```

Expect `Hello Nixspan` and `1 2 14` respectively.

For example, run `sort input.txt | uniq -c` inside the shell.
Numeric sort accepts signed decimal keys, fractions and decimal exponents.
The runtime retains up to 18 significant decimal digits before conversion to double.
It does not implement hexadecimal floats, special values or correctly rounded conversion for every decimal.
The upstream sort reads its input into memory. Use bounded inputs for large-file comparisons.

### Filesystem ports

Run these checks in a disposable directory under the shell's initial working directory.
The suite creates a fresh tree for each run and verifies that recursive deletion preserves a sibling file.

| Command | Windows behavior |
| --- | --- |
| `mkdir -p` | Creates missing parents. Directories inherit Windows ACLs. Explicit Unix modes (`-m`) return an error. |
| `rm -r` | Traverses one child name per directory handle. Rejects final `.` and `..` operands before traversal. |
| `ls -la` | Shows UTC timestamps and the synthetic identity. Permission dashes carry no ACL information. The confined root omits its parent. |
| `cp -r` | Checks directory identities before descending and limits nesting to 64 levels. |
| `cp -p`, `cp -a` | Rejects Unix ownership and mode preservation before creating the destination. |
| `mv` | Uses Native rename within the working tree on one volume. |
| `touch` | Uses UTC for numeric dates, including dates without a zone. Windows timestamps have 100 ns precision. |

The [copy checks](../ports/sbase/0.1/copy-check.c) run before the upstream same-file check.
The bootstrap renames that helper symbol at compile time and keeps the original source intact.
The [calendar implementation](../src/calendar.c) supports the numeric formats used by `touch`.
The shell captures output until command completion and enforces a 30-second timeout.
Use finite commands for interactive checks. Long-running `tail -f` sessions need a streaming shell.

The [filesystem test](fs-test.c) re-enters a lowercase-drive cwd and compares file identities after restoring the Unix path.
It distinguishes a missing file (`ENOENT`), a denied open (`EACCES`) and the confined root boundary (`EACCES`).
Run `build.cmd`, `llvm.cmd sbase` and `llvm.cmd fish-shell` in that order.
Run `build\clang\runner.exe --fish-ls` for the [long listing regression](ls-metadata.fish).
It runs actual Fish in a disposable tree, checks sorted listings and keeps stdout and stderr separate.
The fixture distinguishes a denied open from a Windows sharing violation (`EBUSY`).
A directory can allow enumeration even if opening some entries fails. For example, compare `ls` and `ls -la` after `cd /c`.
Native `/dev/null` is an exact-name virtual character device with synthetic metadata.
Reads return EOF and writes discard data. Seeking with a supported origin returns zero.
The descriptor retains its access mode across dup, fork and Native exec. FD_CLOEXEC still drops it on exec.
The device needs no inheritable Windows handle. No other device name is enabled by this mapping.
The [file tests](fs-test.c) cover access, poll and metadata. The [descriptor tests](fd-test.c) verify inheritance.

Native `getcwd(NULL, 0)` allocates a UTF-8 path. The caller owns the result.
A nonzero size still limits the allocation. Insufficient space returns ERANGE.
`access` and `eaccess` probe the requested NT rights with the process token.
They reject writes to multiply linked files and never create, truncate or execute anything.
The final operation checks rights again. A successful X_OK check does not validate a PE image.

The Windows runner creates one disposable file with a restricted DACL and independently checks the denied open.
It holds a private cleanup handle and leaves existing ACLs unchanged.

`lstat` reports the final Nixspan system-file symlink and its UTF-8 target length, even for dangling links.
The tests also cover intermediate directory links and a trailing slash that requires a directory.
These fixtures use the MSYS-style `!<symlink>` format.
The SYSTEM attribute alone is insufficient. A readable ordinary system file retains its regular type.
A recognized but malformed link payload fails. Permission and sharing failures propagate.

For Windows junctions, `lstat` and `readlink` open only the final reparse point, without resolving its target.
The runtime checks the response length and UTF-16 offsets and translates drive paths to Unix spelling.
The same decoder accepts Windows symbolic links with drive or relative targets. Unknown reparse tags and UNC targets remain unsupported.
The Windows test creates a junction and separately attempts an unprivileged symbolic link.
A reported skip means the host denied creating the symbolic link. It does not count as a passing Windows symlink test.
Traversal through a Windows reparse point, including `stat`, `chdir` and intermediate components, stays blocked.
Both STATUS_UNTRUSTED_MOUNT_POINT and STATUS_REPARSE_POINT_ENCOUNTERED map to EACCES.
The runtime supports read-only directory opens with `openat` and `O_DIRECTORY`.
The SDK accepts `openat(dirfd, ".", O_DIRECTORY)` and `fstatat(dirfd, ".", ...)`.
Directory opens keep an independent cursor. Child paths reject parent traversal and Windows reparse points.
Descriptor-relative `renameat` keeps the original source and destination directory handles.
The confined pacman process rejects relative directory handles for this operation.
Nonblocking `F_SETLK` uses an open file handle. Unlock the exact byte range that was locked.
Windows file locks can also affect reads and writes. The SDK does not emulate POSIX lock merging.
The Native SDK delivers registered SIGUSR1 and SIGUSR2 handlers at poll and select checkpoints.
Register the handlers before fork. Only a direct parent can notify its live child through these events.
The SDK probe compares live handles, allocations and descriptors across repeated success and failure cases.
The existing descriptor limit bounds recursive deletion depth.
Run the filesystem and libc checks after a full LLVM build.

```powershell
.\llvm.cmd all
.\build\clang\runner.exe --fs-bench
.\build\clang\runner.exe --libc-bench
```
