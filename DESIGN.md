# Goal

Build a lightweight MSYS2-like Unix environment on Windows x64, with Fish as the primary interactive shell.
Keep the current user's Windows access token and standard security protections.
Measure performance against the user's existing MSYS2 workflow before claiming an improvement.

## Source ownership

Dependencies flow from ports → POSIX/SDK → private Windows core. Host tools prepare inputs and build the sysroot.
Implement reusable POSIX behaviour once in the SDK. Keep program-specific changes small and reviewable.

| Owner | Location and responsibilities |
| --- | --- |
| Versioned port | `ports/<project>/<version>/` owns the pristine source pin, recipe, adapters and necessary patches. See [Awk](ports/awk/20261106/prepare.py), [Bash](ports/bash/5.3.20/build.sh), [Fish](ports/fish/4.9.3/shell.py), [sbase](ports/sbase/0.1/build.sh) and [BusyBox-w32](ports/busybox-w32/FRP-6354-g5f09fb446/build.sh). |
| Public POSIX SDK | `include/posix/` overlays `include/libc/` and `include/` for the cross compiler. `src/posix/` builds into posix.lib. Shared C functions also live in `src/stream.c`, `src/identity.c` and `src/calendar.c`. The Rust SDK lives in `src/rust/posix/`. |
| Windows core | `src/core/` owns private NT process declarations and the launcher’s token and image checks. Handle transfer and console transport still span `src/win32-*` and parts of `src/{runtime,fs,io,tty}.c`. Keep these internals out of public headers. |
| Build host | `tools/cross/` contains the compiler driver, bootstrap, Unicode generator, import definition and sysroot export. Make and Patch in `tools/host/make-patch.sh` serve multiple ports. |

Keep original archives in the ignored build cache. Verify each pinned digest before extracting a fresh working copy.
Apply explicit patches only to that copy. Keep generated files, build products and upstream trees out of Git.

### Patch ownership

| Port | What stays local | What can be shared |
| --- | --- | --- |
| Fish 4.9.3 | `shell-sdk` binds Cargo dependencies. `shell-spawn` selects spawn and rejects process replacement. `shell-std` adapts paths, terminal fields and temp directories. | `cargo-windows` bridges OS strings, errno and private directory creation. Keep those primitives, process groups and TTY semantics in the Rust SDK. |
| Fish fixtures and OMF | `nixspan` adapts no_std components. `common`, `readable` and `stdio` connect test descriptors. `omf-043699af-drive-paths` fixes the package loader. | Reuse descriptor and poll support. Keep fixture wiring and OMF path assembly outside the runtime. |
| Awk 20261106 | `parse-win64` round-trips integer tokens through intptr_t on LLP64. Only the parser knows this representation. | Share hosted streams, path checks and file policy. |
| sbase 0.1 | `ls-win64` fixes formatting and comparisons. `ls-metadata` handles individual errors. `ls-color` controls display. `sed-bounds` protects counted copies and growth. `date-format` checks formatting failure. `hostname-short` adds -s. | Share stat errors, terminal detection, checked allocation, strftime and gethostname. Keep each program's response local. |
| GNU Bash 5.3.20 | Control build with zero Nixspan source patches. Apply only GNU updates 001–020 and select object flags in `rules.mk`. | The SDK supplies envp, signals, descriptors and terminal operations. |
| BusyBox-w32 FRP-6354 | `nc-input` handles read errors and rejects disabled options. `telnet-console` adapts termios and removes unsupported suspend. `telnet-pipe` drains decoded data into a synchronous pipe before waiting again. `console-size` keeps the ioctl helper available without extra applets. | Share [Telnet constants](include/posix/arpa/telnet.h). This [client build](tests/README.md#cross-build-the-network-clients) uses the upstream Windows socket layer. |

## Packaging

Maintain the SDK, runtime, build recipes and small, versioned patches.
Prefer the original build system. Keep host tools separate from the target sysroot.
Run Native target tests on Windows. Keep cross-build probes unknown unless measured on the target.
The [Native cross compiler](tests/README.md#native-cross-compiler) separates configure's build helpers from target programs.
Use a real target probe before caching any execution results.
Use [sbase](tests/README.md#upstream-sbase-checks) as the Make example.
The [Fish component probe](tests/README.md#native-fish-component-checks) tests Rust libraries on the Native ABI.
The full shell connects the Rust Windows target to the Nixspan SDK.

### Fish 4.9.3 integration boundary

The [full shell recipe](ports/fish/4.9.3/shell.py) uses the release archive, Cargo and Fish's original binary entry point.
It keeps the Windows Rust target, with no forced Unix configuration.
The [SDK](src/rust/posix) provides selected Rust interfaces for descriptors, paths, terminal modes, signals and processes.
The main shell uses Windows std and the Microsoft CRT. Its Native sbase children use Nixspan libc.
The shell has no dependency on the MSYS2 or Cygwin runtime.

Fish parses the command line, resolves redirections and builds each pipeline.
It uses its upstream PosixSpawner for external stages.
The [launcher](src/win32-launch.c) resolves /bin beside the shell, with no Win32 PATH search.
The launcher starts each Native child suspended with handle inheritance disabled.
It checks the image, PID, thread, Windows token and integrity level before transferring handles.
Each child has a private mailbox and a job object that terminates the child when the shell exits.
Native children receive only the selected synchronous pipe and regular file handles.
The private channel serves console streams, NUL and host pipes such as Windows OpenSSH.
Each message has a checked operation and a payload of at most 4096 bytes.
The monitor retains overlapped handles and waits for pending I/O to complete, even during cancellation.
The Rust monitor waits for process exit and dispatches SIGCHLD from a normal thread outside the process lock.
The shell tracks logical groups of its own children. PIDs alone grant no access to other Windows processes.
Do not run Native fork inside a threaded Windows std process.

The experimental shell accepts up to 256 logical descriptors and 64 live external stages.
Only descriptors 0, 1 and 2 cross the spawn boundary.
The shell uses the caller's Windows token. Fish file access follows Windows ACLs.
The Rust SDK creates private files and directories with protected owner-only DACLs.
Native filesystem calls retain their separate current-directory boundary.
The display UID and GID are placeholders (65534). File metadata has no mapped owner.
The prompt reads USERNAME and COMPUTERNAME for display. Neither value authorizes a request.
Unsupported process replacement, fork in Fish, permission changes and resource-limit updates return errors.
Only session-local groups and selected signals are implemented. Ctrl+Z, suspend and resume remain open.

The [Native component test](tests/README.md#native-fish-component-checks) uses core and alloc.
The [Cargo dependency fixture](tests/README.md#locked-fish-cargo-checks) uses a separate, smaller descriptor table.
Its [fixed pipeline](tests/fish-bridge.c) checks Rust pipe transfer to a single-threaded Native fork and exec launcher.
Neither fixture runs the Fish parser. Keep their results separate from [full shell checks](tests/README.md#fish-shell-checks).

The [interactive profile](tests/README.md#interactive-color-and-drive-completion) supplies session-local colors for private Fish launches.
The profile leaves Fish completion and editing to the upstream reader.
Native ls uses directory type hints for display only and checks the actual output descriptor before coloring.
Pipes and redirected files receive no automatic ANSI decoration.

### GNU Bash 5.3.20

The [Bash recipe](ports/bash/5.3.20/build.sh) targets the Native ABI with GNU Readline.
The [console entry](src/bash-console.c) starts the real interpreter in the adjacent bin directory.
The interpreter handles editing, completions, command parsing, fork and pipelines.
The console selects only the session settings. It skips startup files and leaves history off disk.
A separate launch ticket permits a bounded job of up to 16 processes, including Native exec wrappers.
Each Native parent accepts up to eight direct children. The launcher restores the console modes on normal exit.
GNU jobs.c records every pipeline stage. Bash computes PIPESTATUS and pipefail from the actual wait results.
Only the cross SDK selects the cooperative fork protocol. Ordinary Native forks allocate no control events.
Two private events carry voluntary stops and resumes. A wait-only process handle detects parent exit.
The parent accepts a resume only after observing a stop on the original child handle.
No Windows PID lookup or forced thread suspension is involved.

Interactive Bash has a private interrupt event. The Win32 callback only records the console group and signals this event.
Each direct stage starts suspended. The controller assigns its job before resuming it.
No child inherits the controller's event or its job handles.
GNU Bash hands off the terminal in each child with SIGTTOU blocked.
A direct child may claim only its own group from the controller. A private event confirms this claim.
The parent checks both its private records and the current terminal group before interrupting a pipeline.
It locks the terminal transaction and group table before terminating only matching job objects.
Actual STATUS_CONTROL_C_EXIT results map to SIGINT in waitpid. Bash computes the shell status.
This does not implement arbitrary signal handlers in external programs.

The standalone launcher also supplies one wait-only event for cooked console input.
Fork preserves this event while a terminal input descriptor exists.
Exec passes it only with surviving terminal input, including aliases. Closing the last input releases it.
An output-only process keeps the shared terminal port. It receives neither the read event nor the controller's interrupt event.
A Win32 worker reads a line into a private buffer. Native drops the shared lock while waiting for completion.
This lets another stage write output before the next line arrives. Raw editing still uses the direct request path.
The launcher cancels and joins outstanding input before returning to raw mode or releasing the session.
No worker runs inside the Native interpreter or stays idle between reads.

Only a shell ticket enables lookup of /bin/name. A nested exec retains it only for the same installed shell.
At startup, a shell records its kernel-reported image path before the first fork.
After relocating a previously run package, querying the clone can give the wrong command directory.
Each new interpreter captures its own path. Fork preserves that name without passing a directory handle.
Command resolution locks each directory before opening the next component.
No PATH from Windows, caller-selected install directory or inherited directory handle selects a command.
The runtime rejects reparse traversal, hard-linked files, reserved names and non-Native images.
An explicit shell can enumerate /bin for command completion. Its private directory handle never enters the descriptor table.
Enumeration checks each candidate relative to that handle and strips a single .exe suffix.
Execution always repeats the locked path walk and Native image checks.
Command discovery grants no permission to read executable contents, change directory there or modify the installation.
The starting directory remains the Native filesystem boundary, including for absolute drive paths.
These checks protect runtime operations. Native code itself runs with the caller's token.

In raw mode FIONREAD reports the bytes in the next available scalar or its buffered remainder.
The console keeps at most three trailing UTF-8 bytes per shell output stream.
Byte streams and redirected files bypass console conversion.
Native /dev/null uses a descriptor with discard and EOF operations. It never opens a Windows device path.
Its stat information describes the virtual device. Native handle transfer carries only a tag and validated access flags.
See the [terminal checks](tests/README.md#gnu-bash) for the current limits on Bash job control.

### Optional Bash console clients

This package is experimental. Its broker and client pipelines still need end-to-end Windows verification.

The optional [client package](tests/README.md#bash-client-package) uses the same upstream GNU Bash interpreter.
Each adapter in `bin` is a Native executable. The launcher passes the client key in a private shell ticket.
The shared terminal section contains no client key. Only nested Bash and installed adapters retain the key across exec.
The [host](src/core/client-host.c) asks Windows for the connecting process and verifies membership in the launcher's job.
It also checks the token, installed image name and Native PE before offering a session proof.
The [adapter](src/core/client-entry.c) verifies that proof before sending arguments and descriptors.
The host selects one of three fixed console images. It accepts neither an executable path nor a PID from the request.
The kernel checks and retained handles authorize launches. Treat the session's Native code and installation as trusted.

The console wait loop handles up to eight clients without a new listener thread.
Only the selected standard streams reach each single-process client job. Closed or incompatible streams fail.
When an adapter exits, the host closes its client job. An interrupted pipeline can therefore release its sockets.
The host checks the launch directory against the session root and blocks reparse traversal.
Windows clients retain the account's Windows file permissions. Native path confinement cannot restrict a Windows client's own file operations.
Use shell redirection for Unix paths. This package supplies a fixed client environment and does not forward general Bash exports.
Unsupported launch requests return status 126. The package supplies no general Win32 executable search.

### Hosted console ports

The [Awk recipe](tests/README.md#one-true-awk) uses the upstream parser and Microsoft CRT streams.
The shell exposes this port as /bin/awk and passes Unix argv and environment entries unchanged.
The launcher validates the fixed image beside the shell and limits its job to one process.
Regular file opens use the [shared filesystem checks](src/fs.c), including link counts before truncation.
The CRT adapter rejects embedded shell commands. The filesystem layer currently assumes a single-threaded caller.
The process manifest selects UTF-8 for argv and the environment.
For attached consoles the launcher selects UTF-8 while a hosted port uses the corresponding input or output.
Concurrent ports share the setting. The shell restores the previous page on last release if still unchanged.
This affects other users of the same console during the command. File and pipe bytes are unchanged.

### Windows clients and prompt functions

The [image table](src/rust/posix/interop.rs) also maps three Windows clients in the shell's virtual /bin.
Git uses the optional MinGit tree next to Fish. SSH and curl use the Windows system directory.
The shell never searches the Windows PATH or the working directory for these images.
Global Git directory options and selected SSH file options accept Unix drive paths.
Later arguments, including commit messages and remote commands, stay literal.
Curl receives literal URLs and options. Use Fish redirection for Unix output paths.
The client PATH contains its executable directory and the Windows system directory.
MinGit has no bundled less. Git receives PAGER=cat when neither PAGER nor GIT_PAGER is exported.
HOME and JAVA_HOME accept drive paths. This does not add a general Windows command dispatcher.

Clients run with the caller's Windows token and file permissions.
Git and SSH can start helpers within a 16-process job. Curl has a single-process job.
The client job has no Native filesystem confinement. Use trusted tools and repositories.
The launcher checks a locked, non-reparse console image and verifies the suspended process.
SSH and curl can have servicing hard links. Each requires its exact system path and TrustedInstaller owner.
Other images retain the single-link check. Only explicit copies of the three standard handles cross the client boundary.
Windows creates the suspended process inside its job. Closing the job terminates any remaining helpers.
The Native launcher retains its separate handle-transfer protocol and single-process limit.

The [interop checks](tests/README.md#windows-clients-and-oh-my-fish) load Oh My Fish and its upstream default theme.
The [package path patch](ports/fish/4.9.3/omf-043699af-drive-paths.patch) prevents accidental double slashes on drive paths.
Check OMF command discovery independently from the visible theme.
The optional [lightweight prompt](ports/fish/4.9.3/prompt.fish) reads one Git status stream for a trusted working tree.
These checks use private sessions. Persistent history requires a separate test.

## Reusable Native workers (proposal)

Match Linux end-to-end latency for the same commands and pipelines on the same hardware, without sacrificing security or stability.
Balance speed and memory use by eliminating unnecessary work in the launch path before allocating more memory to the worker pool.

### Session design

A Rust daemon guards the boundary between callers and Native workers. It admits requests, limits resource use
and keeps a small pool of ready processes per shell session. The parent launcher retains the process handles
and independently enforces which commands may run. A daemon reply alone must never authorize execution.

Any Nixspan launcher can use the same protocol. A ready process can run its own executable or one of several
utilities linked into a shared worker image. Bind arguments, environment, working directory and descriptors
at dispatch. Run one command per process, then refill in the background while demand lasts.
This moves creation off the critical path on a hit. Use the same access policy for ordinary launches on a miss. Reject unsafe requests.

### Safety and stability

- Use only publicly documented, supported interfaces. Existing private NT launch and clone calls do not qualify for this design.
- Keep request handling in safe Rust. Bound message sizes and queues, check lengths before copying and reject arithmetic overflow.
- Isolate each child in its own process. Enforce [access rights](https://learn.microsoft.com/en-us/windows/win32/procthread/process-security-and-access-rights)
  that prevent direct access to the daemon, parent, siblings and unrelated processes. Pass only the required I/O handles.
- Let the parent interrupt a command and, after a bounded wait, terminate only its verified [job](https://learn.microsoft.com/en-us/windows/win32/procthread/job-objects).
  Never target a process by PID alone. Keep cancellation and child reaping available even if the daemon hangs.
- Cap memory, handles and concurrent starts. A crash or timeout must stay local to the affected request or session.
  Never replay a command that may have started.

### Acceptance

Compare end-to-end latency with Linux under the same workload. Require process isolation, no buffer overflows
and reliable cancellation without system stalls. Test only with processes and files created by the test harness.
Keep Windows protections enabled and stop if testing could interfere with the user's work.

## Daily workflow acceptance plan

These are planned checks. Record the implementation behind each command in test results.

| Execution path | Checks |
| --- | --- |
| Nixspan port | Upstream Fish with Unix paths, history, completions, editing, pipelines, jobs, Ctrl+C and a fast Git prompt. Keep Bash as a separate compatibility goal. |
| POSIX utilities | Exercise grep, sed, find, awk, rg, sort, uniq, ls, rm, rmdir, mkdir, cp, mv, cat, head and tail. Record which commands run on Nixspan. |
| Process tools | Verify ps and kill with explicit scope and permissions. The current nsh builtins only manage the shell's own jobs. |
| Windows interoperability | Run Git, OpenSSH and [system curl](tests/README.md#windows-curl-pipelines) from Fish. Check argument boundaries, pipes and exit status. |
| Network clients | Exercise nc and telnet clients. Do not install or start remote login servers. |
| MSYS2 reference | Repeat the same workflows on the existing MSYS2 installation and record versions, plugins and prompt settings. |

Keep MSYS2 reference results separate from Native ports and Windows interoperability.
The test shell and Windows executable dispatch alone cannot demonstrate Fish compatibility.
Leave top and htop until last. Neither blocks the first release.

## Benchmark protocol

Use the same machine, repository, Git executable, terminal and comparable Fish settings.
Record cold first prompt, warm ordinary prompt and Git prompt latency separately.
Measure clean and dirty repositories. Report sample counts, median and P95.
Measure idle working set and private committed memory separately, including the terminal broker and any resident helpers.
Use the [paired ConPTY driver](tests/README.md#paired-fish-measurements) for repeatable new-process and warm prompt measurements.
Measure cold boot separately. Investigate measured differences before attributing latency to a specific component.

## Utility backlog

Run `python3 ports/sbase/0.1/backlog.py` after downloading the pinned sbase 0.1 archive.
It checks the archive digest and subtracts the target recipe from upstream BIN.
The current baseline builds 43 of 97 programs. The remaining 54 are listed below.

```text
cal chgrp chmod chown chroot cksum cols cron
dd du ed env expr flock getconf kill
link ln logger logname md5sum mkfifo mknod mktemp
nice nl nohup od printf readlink renice seq
setsid sha1sum sha224sum sha256sum sha384sum sha512-224sum sha512-256sum sha512sum
sponge sync tar tee test tftp time tty
uudecode uuencode which xargs xinstall yes
```

Fish runs [Native sed](tests/README.md#native-sed) and [hosted Awk](tests/README.md#one-true-awk).
Keep xargs in the sbase backlog. Track rg separately.
Keep system-wide ps and kill distinct from nsh's session-local job controls.
Fish maps [nc and telnet](tests/README.md#fish-client-lookup) to the two optional BusyBox-w32 console clients.
Both receive Unix arguments and run with Windows file permissions. They provide no Native socket API.
Keep server applets disabled.
Keep JDK and Maven setup in the user's own workflow.
Leave top and htop until last.
