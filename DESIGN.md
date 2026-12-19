# Goal

Build a lightweight MSYS2-like Unix environment on Windows x64, with Fish as the primary interactive shell.
Keep the current user's Windows access token and standard security protections.
Measure performance against the user's existing MSYS2 workflow before claiming an improvement.

## Packaging

Maintain the SDK, runtime, build recipes and small, versioned patches.
Prefer the original build system. Keep host tools separate from the target sysroot.
Run Native target tests on Windows. Keep cross-build probes unknown unless measured on the target.
The next packaging experiment should use a utility that already ships configure.
Use [sbase](tests/README.md#upstream-sbase-checks) as the Make example.
The [Fish component probe](tests/README.md#native-fish-component-checks) tests Rust libraries on the Native ABI.
The full shell connects the Rust Windows target to the Nixspan SDK.

### Fish 4.9.3 integration boundary

The [full shell recipe](tools/fish/4.9.3/shell.py) uses the release archive, Cargo and Fish's original binary entry point.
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

The experimental shell accepts up to 256 logical descriptors and 64 live Native children.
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

## Daily workflow acceptance plan

These are planned checks. Record the implementation behind each command in test results.

| Execution path | Checks |
| --- | --- |
| Nixspan port | Upstream Fish with Unix paths, history, completions, editing, pipelines, jobs, Ctrl+C and a fast Git prompt. Keep Bash as a separate compatibility goal. |
| POSIX utilities | Exercise grep, sed, find, awk, rg, sort, uniq, ls, rm, rmdir, mkdir, cp, mv, cat, head and tail. Record which commands run on Nixspan. |
| Process tools | Verify ps and kill with explicit scope and permissions. The current nsh builtins only manage the shell's own jobs. |
| Windows interoperability | Invoke Git for Windows, Windows OpenSSH client, JDK and Maven from Fish. Check PATH, JAVA_HOME, mvn.cmd, Unix paths, spaces, argument boundaries and exit status. |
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
Investigate measured differences before attributing latency to a specific component.

## Utility backlog

Run `python3 tools/sbase/backlog.py` after downloading the pinned sbase 0.1 archive.
It checks the archive digest and subtracts the target recipe from upstream BIN.
The current baseline builds 40 of 97 programs. The remaining 57 are listed below.

```text
cal chgrp chmod chown chroot cksum cols cron
date dd du ed env expr flock getconf
hostname kill link ln logger logname md5sum mkfifo
mknod mktemp nice nl nohup od printf readlink
renice seq setsid sha1sum sha224sum sha256sum sha384sum sha512-224sum
sha512-256sum sha512sum sponge sync tar tee test tftp
time tty uudecode uuencode which whoami xargs xinstall
yes
```

Fish runs a [Native sed pipeline](tests/README.md#native-sed). Prioritize awk and xargs next.
Track awk and rg separately from sbase.
Keep system-wide ps and kill distinct from nsh's session-local job controls.
The client backlog includes nc and telnet.
Validate Git, SSH client, JDK and Maven interoperability from Fish.
Leave top and htop until last.
