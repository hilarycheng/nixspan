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
Fish itself still needs Unix process, terminal and standard library support.

### Fish 4.9.3 integration boundary

Run both [component tests](tests/README.md#native-fish-component-checks) and the [Cargo diagnostic](tests/README.md#locked-fish-cargo-checks).
The two builds share upstream FdReadableSet and use different runtime backends.
The Native build uses core and alloc. It can poll inherited pipes and foreground raw input.
The Windows std build includes fish-common. Its private pipes use Windows handles and thread synchronization.
Those pipe numbers have no meaning in a Native child.

The full Windows target stops during compilation of the fish library.
Rust reports `target_family="windows"` for x86_64-pc-windows-msvc.
The locked nix 0.31.3 crate gates its API with `#![cfg(unix)]`.
Supplying C declarations cannot expose Unix Rust modules or change the target standard library.
Fish's threads/threads.rs registers pthread_atfork, switches signal masks and starts Rust worker threads.
Its fork_exec/postfork.rs calls fork. The current Native runtime supports only single-threaded callers.

The [transfer test](tests/fish-bridge.c) passes selected pipe endpoints to a single-threaded Native launcher.
It checks EOF, close-on-exec, a wrong endpoint and child status with a live Rust worker.
The fixed cat and grep pipeline uses a blocking Rust reader for child output.
The next step needs readiness notifications for remote writers and integration with Fish's executor.
Keep signal delivery separate from mutex-based pipe notifications.
Do not run Native fork inside a threaded Windows std process.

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
The current baseline builds 38 of 97 programs. The remaining 59 are listed below.

```text
cal chgrp chmod chown chroot cksum cols cron
date dd du ed env expr flock getconf
hostname kill link ln logger logname md5sum mkfifo
mknod mktemp nice nl nohup od printf readlink
renice sed seq setsid sha1sum sha224sum sha256sum sha384sum
sha512-224sum sha512-256sum sha512sum sponge sync tar tee test
tftp time tty uname uudecode uuencode which whoami
xargs xinstall yes
```

After Fish accepts commands and runs its own pipeline, prioritize sed, awk and xargs.
Track awk and rg separately from sbase.
Keep system-wide ps and kill distinct from nsh's session-local job controls.
The client backlog includes nc and telnet.
Validate Git, SSH client, JDK and Maven interoperability from Fish.
Leave top and htop until last.
