# Nixspan Security Review

- **Type:** Static security audit (no builds or tests executed)
- **Commit:** `0fbc011` (`perf(daemon): verify module digests at staging and compare pair tags at launch`)
- **Scope:** Worker pool (`src/core/worker-pool.*`, `src/core/session-daemon.*`, `src/core/prewarm.h`, `src/core/warm.h`, `src/core/prompt-pool.h`, `src/core/fish-*.h`, `src/core/tool*.h`), shared pool daemon (`src/daemon/*`), process launcher and client host (`src/win32-launch.*`, `src/core/client-host.*`, `src/core/client-entry.c`, `src/runtime.c`, `src/exec.c`, `src/io.c`, `src/mapping.c`, `src/hosted*.c`), C POSIX runtime/libc (`src/fs.c`, `src/tty.c`, `src/stream.c`, `src/format.c`, `src/regex.c`, `src/fnmatch.c`, `src/heap.c`, `src/posix/*`), and Rust POSIX SDK (`src/rust/**`). Upstream ports (`sbase`, `bash`, `fish`, `git`, `awk`, `busybox`) are out of scope.
- **Threat Model:**
  - **In scope:** (1) Compromised/untrusted child or worker processes attempting to access, tamper with, or DoS the daemon, parent launcher, sibling workers, other sessions, or escape job/filesystem boundaries; (2) Malicious inputs (`argv`, `envp`, file paths, reparse points/hard links, file contents, pipe/shared-memory messages, terminal bytes).
  - **Out of scope:** Unrelated non-Nixspan processes running under the same Windows user account.

## Executive Summary

- **Memory safety (OOB / buffer overflow):** Strong across both the C POSIX runtime and the Rust POSIX SDK. No Critical or High buffer overflows, OOB writes, or path-confinement escapes were found. One Low stack over-read exists in `src/core/worker-pool.c`, and one Medium UTF-8 backtracking DoS exists in `src/tty.c`.
- **Process isolation:** Primary risk area, with a sharp split between architectures:
  - **Per-session `worker-pool.c` + `nixspand` (`src/daemon/main.rs`, `protocol.rs`, `session.rs`):** Well-isolated (restricted Low-integrity token, `WIN32K_SYSTEM_CALL_DISABLE_ALWAYS_ON`, creation-time `OWNER_RIGHTS` DACLs, `#![forbid(unsafe_code)]`).
  - **Shared `nxpool` (`src/daemon/shared.rs`, `lease.h`, `native.c`, `transport.c`) and standard Native/client launchers (`src/win32-launch.c`, `src/core/client-host.c`, `src/rust/posix/spawn.rs`):** Contains **1 Critical**, **4 High**, and **7 Medium** findings (cross-process access, job escape, cross-session DoS, `ClientKey` bypass, and Win32 `argv[0]` argument injection).

---

## Findings Index

| ID | Severity | Category | Summary | Primary Locations |
| --- | --- | --- | --- | --- |
| `SEC-001` | Critical | Isolation | Compromised `nxworker.exe`/`nxgitd.exe` can open parent launchers (`fish.exe`/`bash.exe`) with `PROCESS_ALL_ACCESS` | `src/daemon/transport.c:94-102`, `src/daemon/lease.h:115-116` |
| `SEC-002` | High | Isolation / DoS | Leased workers (`role = 3`) can recursively `CLAIM` workers, escape job/tool limits, and permanently exhaust global `nxpool` | `src/daemon/transport.c:43-46`, `src/daemon/shared.rs:325-328`, `src/daemon/lease.h:119-128`, `src/daemon/runner.c:40` |
| `SEC-003` | High | Isolation / Race | Named `Local\NixSpan<nonce>` sections are enumerable in `BaseNamedObjects`; section and worker process/thread DACLs tightened post-creation | `src/win32-launch.c:402-421`, `src/win32-launch.c:446-455`, `src/daemon/native.c:11-16` |
| `SEC-004` | High | Isolation | `client-host.c` does not require client proof of `ClientKey`, allowing keyless Native children in the shell job to launch Win32 clients | `src/core/client-host.c:125-145, 252-266`, `src/io.c:304` |
| `SEC-005` | High | Injection | Hosted Win32 console ports (`awk`, `nc`, `telnet`) pass raw `argv[0]` to `quote()`, enabling UCRT `argv[0]` argument injection | `src/rust/posix/spawn.rs:138-160, 216-224, 260-261` |
| `SEC-006` | Medium | Isolation | `prepare_tty` uses `DUPLICATE_SAME_ACCESS` on TTY section, events, and mutexes | `src/win32-launch.c:232-237, 303-318` |
| `SEC-007` | Medium | Isolation / DoS | `client-host.c:stream()` blocks main console thread on untrusted synchronous handles and duplicates with `DUPLICATE_SAME_ACCESS` | `src/core/client-host.c:207-221` |
| `SEC-008` | Medium | Isolation | Rust `posix_spawn` ignores `FD_CLOEXEC` on descriptors `0`, `1`, and `2` | `src/rust/posix/fd.rs:459-466`, `src/rust/posix/spawn.rs:85-99` |
| `SEC-009` | Medium | Isolation | Omitting `PATH` in `envp` bypasses restricted `PATH` for Win32 clients (`git`, `ssh`), falling back to CWD search | `src/rust/posix/spawn.rs:173-215`, `src/rust/posix/interop.rs:138-153` |
| `SEC-010` | Medium | Integrity | Untrusted child exit code `0x40000000 \| n` spoofs signal termination or causes `waitpid` to return `EINVAL` | `src/rust/posix/process.rs:184-190`, `src/rust/posix/wait.rs:39-44` |
| `SEC-011` | Medium | DoS | `daemon_snapshot` calls `CancelSynchronousIo` once before `WaitForSingleObject(thread, INFINITE)` | `src/core/fish-daemon.h:103-109` |
| `SEC-012` | Medium | DoS | `tty_write()` backtracks unboundedly over UTF-8 continuation bytes on >4096-byte writes, returning `EIO` | `src/tty.c:330-340` |

---

## Critical Findings

### `SEC-001` — Compromised `nxworker.exe` / `nxgitd.exe` Can Open Parent Launchers with `PROCESS_ALL_ACCESS`
- **Severity:** Critical
- **Locations:**
  - `src/daemon/transport.c:94-102`
  - `src/daemon/lease.h:115-116`
  - `src/win32-launch.c:446`
  - `src/core/fish-daemon.h:71`
- **Root Cause:**
  - Unlike `src/core/worker-pool.c:54-81` (which runs workers under `CreateRestrictedToken` + `WinLowLabelSid`), `nxpool` (`nxworker.exe`) and `fish-daemon.h` (`nxgitd.exe`) run workers under the user's full unrestricted Medium-integrity token.
  - `nxpool.exe` protects its own process handle with `D:P(A;;GA;;;SY)(A;;0x00121000;;;OW)` in `shared_init()`. However, when `NX_POOL_CLIENT` is compiled into parent launchers (`fish.exe`, `bash.exe`, `bash-native.exe`, `fish-pool.exe`), `shared_init(FALSE)` returns early at `src/daemon/transport.c:95` before applying that process DACL. Parent launchers therefore keep the default user DACL (`PROCESS_ALL_ACCESS` for the user).
  - `src/daemon/lease.h:116` also writes the caller launcher's PID directly into `box->caller`.
- **Trigger / Impact:** A compromised `nxworker.exe` or `nxgitd.exe` reads `box->caller` (or `getppid()`), calls `OpenProcess(PROCESS_ALL_ACCESS, FALSE, caller_pid)` on the parent shell (`fish.exe` / `bash.exe`), and gains arbitrary memory read/write, handle duplication, and code execution in the parent shell.
- **Recommended Fix:**
  1. Remove the early return at `src/daemon/transport.c:94-96` (or apply the `D:P(A;;GA;;;SY)(A;;0x00121000;;;OW)` process DACL in all Nixspan parent launchers at startup).
  2. Where utilities do not require full user filesystem access, launch workers under a restricted / Low-integrity token following the `src/core/worker-pool.c` pattern.

---

## High Findings

### `SEC-002` — Leased Workers (`role = 3`) Can Recursively `CLAIM` Workers, Escape Job/Tool Isolation, and Permanently Exhaust Global `nxpool`
- **Severity:** High
- **Locations:**
  - `src/daemon/transport.c:43-46`
  - `src/daemon/shared.rs:325-328, 356`
  - `src/daemon/lease.h:90-135`
  - `src/daemon/native.c:36-40`
  - `src/daemon/runner.c:40`
- **Root Cause:**
  - `peer()` (`src/daemon/transport.c:43-46`) assigns `role = 3` to any active leased worker, and `transaction()` (`src/daemon/shared.rs:325`) permits `role == 3` to issue `CLAIM`.
  - **Job escape & privilege escalation over sibling worker:** A newly claimed worker `W2` is created in a fresh job not nested under the parent shell's job, and `nxpool` closes its own `c->pi.hProcess`/`c->job` handles after leasing. Because `W1` receives `ticket.job` and `ticket.process` with `PROCESS_DUP_HANDLE` (`lease.h:119-121`), `W1` can:
    - Call `DuplicateHandle(ticket.process, (HANDLE)-1, GetCurrentProcess(), &full, PROCESS_ALL_ACCESS, FALSE, 0)` to obtain `PROCESS_ALL_ACCESS` on `W2`, bypassing `private_acl` and `permit`.
    - Duplicate `ticket.job` into `W2` so `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` does not trigger even after the parent shell terminates `W1`.
  - **Global cross-session DoS:** `nxpool` is shared across all Fish and Bash sessions with global caps of 64 leases (`leases[64]`), 64 processes / 256 MiB (`group_job`), and 4 named pipe instances (`shared.rs:356`). `runner.c:40` waits on `g.release` with `NULL` (infinite) timeout. A single compromised worker can claim all 64 slots, hand their job handles to a surviving leased worker, and leave them parked indefinitely, permanently wedging `nxpool` for every session. Holding all 4 pipe instances similarly starves all sessions.
- **Recommended Fix:**
  1. Disallow `role = 3` leaf utilities from issuing `CLAIM` (allow only verified shell launchers, or enforce per-session job nesting, lease quotas, and automatic revocation of descendant leases when the originating shell exits).
  2. Replace the infinite wait at `src/daemon/runner.c:40` (`NtWaitForSingleObject(g.release, FALSE, NULL)`) with a bounded timeout.
  3. Isolate pools per session (or enforce per-session slot/pipe fairness quotas).

### `SEC-003` — Enumerable `Local\NixSpan<nonce>` Mailbox Sections and Post-Creation DACL Tightening Races
- **Severity:** High
- **Locations:**
  - `src/win32-launch.c:402-421`
  - `src/win32-launch.c:446-455`
  - `src/daemon/native.c:11-16`
- **Root Cause:**
  - `child->section` is created as a named section `Local\NixSpan<128-bit nonce>`. Under Windows, `\Sessions\<id>\BaseNamedObjects` grants `DIRECTORY_QUERY` to the logged-on user, so any same-user compromised child can enumerate all active `NixSpan*` section names via `NtOpenDirectoryObject` + `NtQueryDirectoryObject`.
  - **Standard builds (without `NX_SHARED_HOST`):** The section DACL is `D:P(A;;GA;;;OW)`, granting `SECTION_MAP_READ | SECTION_MAP_WRITE | WRITE_DAC` to any same-user sibling, allowing exfiltration of `envp`/`TtyMessage`/`NxEndpoint.key` or tampering with `LaunchOffer`/`NsBinding`/`TtyMessage`.
  - **`NX_SHARED_HOST` builds:** The section is created with `GA` at line 410 and tightened to read-only (`0x00020004`) only at line 418—a race window in which a sibling can acquire a permanent write handle. Even after tightening, any sibling can still open the section read-only and read another sibling's `argv`/`envp`/`endpoint.key`.
  - Similarly, `shared_enroll()` (`src/daemon/native.c:11-16`) applies `private_acl` to `nxworker.exe`'s process and primary thread *after* `RtlCreateUserProcess` (`src/win32-launch.c:446`), leaving a creation-to-enroll window where a sibling can open a `PROCESS_ALL_ACCESS` handle.
- **Recommended Fix:**
  1. Make `child->section` an **anonymous** section (`lpName = NULL`) and duplicate a minimal-rights handle (`SECTION_MAP_READ` for boot/binding mailbox; a separate anonymous section for TTY I/O) into the suspended child, passing the handle value in `LaunchTicket` (matching the existing `permit` pattern at `src/win32-launch.c:464-472`).
  2. Supply `private_acl` directly at process/thread creation time rather than tightening it afterward via `SetKernelObjectSecurity`.

### `SEC-004` — `client-host.c` Lacks Client-Side Authentication of `ClientKey`
- **Severity:** High
- **Locations:**
  - `src/core/client-host.c:125-145, 252-266, 290-296`
  - `src/core/client-port.h:6-7`
  - `src/io.c:304`
- **Root Cause:**
  - `rt_begin_transfer` (`src/io.c:304`) withholds `ClientKey` from ordinary Native utilities so only the shell and installed adapters (`/bin/nc`, `/bin/telnet`, `/bin/curl`) receive it.
  - However, the host pipe `\\.\pipe\NixSpan-<nonce>` is enumerable in `\Device\NamedPipe\`, and `client-host.c` only sends `host->key.proof` from host → client (`PROVE` state, line 261); the client is never required to prove possession of `ClientKey`.
  - Because `host->job` allows up to `TTY_MEMBERS` (16) processes under the same user token, a keyless compromised Native child in `host->job` can spawn `%ls\bin\curl.exe` suspended (automatically inheriting `host->job`), patch its memory/entry point before resuming, connect to the enumerated pipe, satisfy every check in `admit()`, and submit an arbitrary `ClientRequest` to run Win32 `curl`/`nc`/`telnet` outside Native filesystem confinement.
- **Recommended Fix:** Require mutual authentication (client proves possession of a distinct client-auth secret from `ClientKey` before `RECEIVE`), or pass a pre-duplicated anonymous pipe handle exclusively to authorized adapters instead of using an enumerable named pipe.

### `SEC-005` — Win32 `argv[0]` Command-Line Argument Injection for Hosted Console Ports (`awk`, `nc`, `telnet`)
- **Severity:** High
- **Locations:**
  - `src/rust/posix/spawn.rs:138-160, 216-224, 260-261`
- **Root Cause:**
  - Hosted console ports (`awk`, `nc`, `telnet`, where `c.posix() == true`) are Win32 CUI binaries launched via `CreateProcessW` (`ns_prepare_windows`) whose command lines are parsed by Microsoft UCRT `parse_command_line`.
  - Unlike `argv[1..]`, UCRT's `argv[0]` parser does **not** treat `\"` as an escaped quote: inside a quoted `argv[0]`, the first `"` closes the quote unconditionally and any preceding `\` is kept literally.
  - At `src/rust/posix/spawn.rs:260`, `adapter` is filtered to `None` for hosted ports (`!c.posix()`), so `pack()` passes the caller-supplied `argv[0]` directly to `quote()` instead of substituting `&c.image` as it does for `git`/`ssh`/`curl`.
- **Trigger / Impact:** Calling `posix_spawn("/bin/awk", ...)` with `argv[0]` containing `"` (e.g., `awk" -v injected=1 `) produces `"awk\" -v injected=1 "`, which UCRT splits into `argv[0] = "awk\\"`, `argv[1] = "-v"`, `argv[2] = "injected=1"`, injecting arbitrary arguments.
- **Recommended Fix:** For all `ns_prepare_windows` launches (`Image::Port` and `Image::Client`), always substitute `&c.image` for `argv[0]` (or reject `"` in `argv[0]`).

---

## Medium Findings

### `SEC-006` — Over-Privileged `DUPLICATE_SAME_ACCESS` in `prepare_tty`
- **Severity:** Medium
- **Locations:** `src/win32-launch.c:232-237, 303-318`
- **Root Cause:** `duplicate()` uses `DUPLICATE_SAME_ACCESS` on `child->section`, `child->request`, `child->reply`, `guard`, and `groups`, granting `*_ALL_ACCESS` (including `WRITE_DAC` and full state control) to the child. In a multi-process Bash job sharing `TtyPort`, a compromised child can overwrite non-TTY mailbox fields or signal `port.reply` (`EVENT_ALL_ACCESS`) to spoof host responses (console input / `TTY_SIZE`) to the parent shell.
- **Recommended Fix:** Use a dedicated TTY-only section (`SECTION_MAP_READ | SECTION_MAP_WRITE`) and duplicate handles with minimal rights: `EVENT_MODIFY_STATE` for `request`, `SYNCHRONIZE` for `reply`, and `SYNCHRONIZE | MUTEX_MODIFY_STATE` for `guard`/`groups`.

### `SEC-007` — `client-host.c:stream()` Main-Thread Deadlock on Untrusted Handles & `DUPLICATE_SAME_ACCESS`
- **Severity:** Medium
- **Locations:** `src/core/client-host.c:207-221`
- **Root Cause:**
  1. `client_host_step()` runs on the main `ns_wait` console broker thread. Calling `GetFileType(*out)` and `GetFileInformationByHandle(*out, &file)` on a synchronous pipe/file handle held in a blocking synchronous I/O operation by `s->peer` blocks on kernel `FileObject->Lock` indefinitely, freezing the entire console broker.
  2. `DUPLICATE_SAME_ACCESS` preserves excessive access rights (e.g., `DELETE`, `WRITE_DAC`, `FILE_WRITE_ATTRIBUTES`) from the peer handle into both host and Win32 client (`src/win32-launch.c:584` also uses `DUPLICATE_SAME_ACCESS`).
- **Recommended Fix:** Intersect/restrict duplicated handle rights to minimal directional masks (`FILE_READ_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE` or `FILE_WRITE_DATA`/`FILE_APPEND_DATA` + `FILE_READ_ATTRIBUTES | SYNCHRONIZE`) and avoid blocking synchronous file-object queries on untrusted handles on the main console event loop.

### `SEC-008` — Rust `posix_spawn` Ignores `FD_CLOEXEC` on Descriptors `0`, `1`, and `2`
- **Severity:** Medium
- **Locations:** `src/rust/posix/fd.rs:459-466`, `src/rust/posix/spawn.rs:85-99`
- **Root Cause:** `fd::snapshot()` drops `slot.cloexec`. If fd `0`, `1`, or `2` is closed and then reused by an `O_CLOEXEC` open (e.g., `fs::File::open`, since `allocate()` picks the lowest free slot from `0`), `posix_spawn` leaks that handle to the child unless explicitly closed in `file_actions`.
- **Recommended Fix:** Return `(Arc<Open>, bool)` from `fd::snapshot()`; clear `cloexec` on `dest` during `dup2` actions; after applying actions, drop any `slots[0..3]` entry where `cloexec` remains `true`.

### `SEC-009` — Missing `PATH` in `envp` Bypasses Restricted Win32 Client `PATH`
- **Severity:** Medium
- **Locations:** `src/rust/posix/spawn.rs:173-215`, `src/rust/posix/interop.rs:138-153`
- **Root Cause:** `Client::environment()` only rewrites `PATH` if a `PATH=` entry is already present in `envp`. When `envp` omits `PATH` (e.g., `set -e PATH` in Fish), `git.exe` / `ssh.exe` runs without `PATH` and falls back to Windows's default search path (which includes the current working directory), enabling helper binary hijacking from an untrusted directory.
- **Recommended Fix:** Track `saw_path` in `pack()` when `client.is_some()` and append the restricted `PATH=<client_dir>;<System32>` entry before the double-NUL terminator if `PATH` was absent.

### `SEC-010` — Child Exit Code `0x40000000 | n` Spoofs Signal Termination or Breaks `waitpid` (`EINVAL`)
- **Severity:** Medium
- **Locations:** `src/rust/posix/process.rs:184-190`, `src/rust/posix/wait.rs:39-44`, `src/rust/posix/signal.rs:29-35`
- **Root Cause:** `process.rs` infers signal termination solely from the child's exit code (`0x40000000 | 1..=31`) without checking whether the parent actually signaled the child. An untrusted child calling `ExitProcess(0x40000002)` spoofs `SIGINT` (aborting enclosing shell scripts), and `ExitProcess(0x40000010)` (`16`, not a valid `Signal` enum variant) removes the child from `REGISTRY` and causes `wait::waitpid()` to fail with `Err(Error::EINVAL)`.
- **Recommended Fix:** Record `signaled: Option<i32>` on `Child` when `process::signal()` terminates its job, and only decode `SIGNALED | sig` when it matches a parent-initiated signal and `Signal::try_from(sig).is_ok()`.

### `SEC-011` — `daemon_snapshot` Calls `CancelSynchronousIo` Once Before `WaitForSingleObject(thread, INFINITE)`
- **Severity:** Medium
- **Locations:** `src/core/fish-daemon.h:103-109`
- **Root Cause:** If `CancelSynchronousIo(thread)` executes before `daemon_receive` enters `ReadFile`, the cancellation is lost. If the worker fails to exit within `ns_release`'s 3000ms wait and keeps `s->out` open, `WaitForSingleObject(thread, INFINITE)` hangs the Fish prompt thread indefinitely.
- **Recommended Fix:** Use overlapped I/O with a bounded wait (as in `session-daemon.c` / `transport.c`) or retry `CancelSynchronousIo` in a 25ms wait loop like `discard_read` (`src/win32-launch.c:246-251`).

### `SEC-012` — Unbounded UTF-8 Continuation Backtracking in `tty_write()` Causes `EIO` DoS
- **Severity:** Medium
- **Locations:** `src/tty.c:330-340`
- **Root Cause:** `if(n<count) while(n && (s[n]&0xc0)==0x80) --n;` does not bound backtracking to 3 bytes (the maximum UTF-8 continuation length). Writing >4096 bytes where `s[1..4096]` are in `0x80..0xBF` decrements `n` to `0` and returns `fail(EIO)`.
- **Recommended Fix:** Bound the backward scan to at most 3 bytes; if no UTF-8 leading byte is found within 4 bytes, write `TTY_CAP` bytes as raw data.

---

## Low & Defense-in-Depth Findings

- **`LOW-001` (Memory Safety — Stack Over-Read / UB):** `src/core/worker-pool.c:72-76` passes separate stack variables `label` and `sid` to `SetTokenInformation(restricted, TokenIntegrityLevel, &label, sizeof label + size)`. The kernel probes `size` bytes past `label`. **Fix:** Combine `TOKEN_MANDATORY_LABEL` and `BYTE sid[SECURITY_MAX_SID_SIZE]` into a single contiguous struct.
- **`LOW-002` (Job Lifecycle):** `src/runtime.c:277-292, 350` creates the per-child interactive `stage` job without `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`. Grandchildren survive `waitpid` and occupy outer shell job slots until shell exit. **Fix:** Request `JOB_OBJECT_SET_ATTRIBUTES` and set `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` if surviving grandchildren are not required.
- **`LOW-003` (Signal Masking):** `src/rust/posix/signal.rs:57-60, 179-205` stores `MASK`/`PENDING` in `thread_local!`, so `sigprocmask(SIG_BLOCK, ...)` on the main thread does not block `SIGCHLD` (monitor thread) or `SIGINT` (console control thread). `deliver()` also passes `ptr::null_mut()` as `siginfo_t *`.
- **`LOW-004` (`fstatat` Symlink Following / TOCTOU):** `src/rust/posix/sys.rs:35-47` ignores `AtFlags` (always follows symlinks) and resolves the directory fd back to a path via `GetFinalPathNameByHandleW` before calling `fs::metadata`.
- **`LOW-005` (Win32 Client Env Passthrough):** `src/rust/posix/interop.rs:138-160` passes execution-influencing variables (`GIT_SSH_COMMAND`, `GIT_EXEC_PATH`, `GIT_ASKPASS`, `GIT_CONFIG_PARAMETERS`, `SSH_ASKPASS`, `CURL_HOME`) through to Win32 clients unchanged (relevant if untrusted `envp` reaches `posix_spawn`).
- **`LOW-006` (`fs.c` Minor Edge Cases):**
  - `src/fs.c:587-600`: Write-path `acquire_path()` closes `*h` and re-opens by path for MSYS symlink decoding without pinning `FileId` (confinement still holds via `expand_link()` `active == anchor`).
  - `src/fs.c:644-663`, `1538-1550`: Inherent NTFS TOCTOU window between `data.links == 1` check and `NtSetInformationFile(FileEndOfFileInformation)` truncation under concurrent same-user hard-link creation.
  - `src/fs.c:176-186`: `reserved()` shifts unmasked 16-bit `WCHAR` values (`(s[1]|32u)<<8`), causing false-positive `EINVAL` rejection on rare valid Unicode filenames (e.g., `"b\u016fn"` collides with `"con"`); fail-closed, not a bypass.
- **`LOW-007` (Minor Consistency / Correctness):**
  - `src/daemon/shared.rs:64` allows lowercase drive letters (`is_ascii_alphabetic()`), disagreeing with `src/core/prompt-pool.h:76` (`cwd[0] + ('a' - 'A')`) and `warm.h:35` (which rejects lowercase downstream).
  - `src/core/tool-exec.h:81-99`: `rt_dispatch` does not check `IsProcessInJob(r.process, r.job)` (unlike `tool-client.h:50`) and does not close handles in `r` on header validation failure.
  - `src/stream.c:145-150`: `fflush()` after `ungetc()` at file offset 0 attempts `lseek(fd, -1, SEEK_CUR)` (`EINVAL`) and leaves `s->pending == 1`.
  - `src/core/timezone.h:110-120, 134-156`: Fixed-date Windows DST transitions (`wYear != 0`) pass `wDay` (1..31) into `r.week` (1..5), miscomputing the transition date (no memory corruption).
  - `src/win32-launch.c:934-940`: `TTY_SIZE` in `serve()` does not check `child->allowed`.

---

## Verified-Safe Areas (Do Not Regress)

Preserve these existing security invariants when applying fixes:

- **Path confinement (`src/fs.c`, `src/rust/posix/path.rs`):** `RootDirectory` handle pinning + `OBJ_DONT_REPARSE` on every `NtCreateFile`/`NtOpenFile`; blocking of UNC (`\\`), device paths (`\\?\`, `\??\`), ADS (`:`), drive-relative paths, DOS reserved names, and `..` traversal across reparse points or root; `lock_path()` locking every directory component across PE validation and suspended process creation; `links == 1` check before truncation without `FILE_OVERWRITE`.
- **Handle inheritance hygiene:** `rt_clean_handles()` (`src/io.c`) failing closed on `ProcessHandleInformation` (class 51) before `fork`/`exec`; `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` + `PROC_THREAD_ATTRIBUTE_JOB_LIST` on `CreateProcessW`; no `JOB_OBJECT_LIMIT_BREAKAWAY_OK` / `SILENT_BREAKAWAY_OK`; no `OpenProcess(pid)` for `waitpid`/`kill` (retained handles only).
- **Double-fetch-free shared memory:** `receive_launch()` copies and unmaps before validation; `serve()` (`src/win32-launch.c:924-961`) and `src/tty.c` snapshot `volatile` fields into locals before bounds checks.
- **C runtime memory safety:** Linear-time Thompson NFA with compile-time caps in `src/regex.c`; non-recursive `src/fnmatch.c`; `%n` rejection and overflow-checked `src/format.c`; W^X (`PROT_EXEC` rejected) in `src/mapping.c`; `NtCreateHeap` delegation with overflow checks in `src/heap.c`; protected owner-only DACLs on `mkstemp` (`src/fs.c`) and `private_dir.rs`.
- **Per-session worker pool (`src/core/worker-pool.c`, `src/core/session-daemon.c`, `src/daemon/main.rs`):** Restricted Low-integrity token, `WIN32K_SYSTEM_CALL_DISABLE_ALWAYS_ON`, 128-bit CSPRNG pipe name with `FILE_FLAG_FIRST_PIPE_INSTANCE | PIPE_REJECT_REMOTE_CLIENTS`, safe deferred `OVERLAPPED` cleanup, and `#![forbid(unsafe_code)]`.

---

## Recommended Fix Order

1. **`SEC-001`** — Apply `OWNER_RIGHTS` process DACL to all Nixspan parent launchers (`src/daemon/transport.c`).
2. **`SEC-002`** — Block `role = 3` recursive `CLAIM` in `src/daemon/shared.rs` and add a bounded `g.release` wait timeout in `src/daemon/runner.c`.
3. **`SEC-003`** — Replace named `Local\NixSpan*` mailbox sections with anonymous duplicated handles and apply `private_acl` at creation time (`src/win32-launch.c`, `src/daemon/native.c`).
4. **`SEC-004`** — Add client-side authentication (or anonymous handle passing) to `src/core/client-host.c`.
5. **`SEC-005`** — Always pass `&c.image` as `argv[0]` for hosted Win32 ports in `src/rust/posix/spawn.rs`.
6. **`SEC-006` through `SEC-012` + `LOW-001`** — Tighten TTY/client-host handle rights, fix `FD_CLOEXEC` and missing-`PATH` handling in `spawn.rs`, track parent-sent signals in `process.rs`, bound `daemon_snapshot` and `tty_write()`, and make `TOKEN_MANDATORY_LABEL + sid` contiguous in `worker-pool.c`.
