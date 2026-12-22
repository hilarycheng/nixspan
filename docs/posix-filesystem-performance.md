# POSIX filesystem performance in the Fish prompt

## Results

The global Nixspan daemon took 135.59 ms per Fish prompt, compared with 90.68 ms on WSL 2.
Both ran Fish 4.9.3, Oh My Fish with bobthefish, and Git 2.56.1 in the same Windows VM.
The table shows medians from 30 warm prompts with 32 clean tracked files at Nixspan commit `1c3e11a`.

| Work per prompt | Nixspan global daemon | WSL 2 |
| --- | ---: | ---: |
| Full prompt | 135.59 ms | 90.68 ms |
| All 11 Git commands | 100.97 ms | 34.99 ms |
| Unstaged diff | 12.41 ms | 3.32 ms |
| Cached diff | 10.69 ms | 3.12 ms |

## Findings

The copied Git index contained metadata from Linux. Git reread unchanged files on Windows.
Matching the index to Windows metadata reduced the unstaged diff from 64.19 ms to 12.41 ms.

With matching metadata, increasing the file count from 1 to 32 added exactly 31 `lstat()` calls to the unstaged diff.
The `open()` and `read()` counts stayed flat. The diff took 8.04 ms even with one file.
Per-file lookups explain only part of the gap.

Across all 11 Git commands, Nixspan recorded 217 `lstat()` calls and 185 volume queries per prompt.
[Nixspan's metadata helper](../src/fs.c#L690) queries the volume serial number for `st_dev` and computes permissions for each successful lookup.

## File queries in MSYS2 3.6.12

Root and drive mounts default to MOUNT_NOACL. In this mode has_acls() returns false. MSYS2 derives permissions from file type, read-only attributes and extension. It may reopen the file to check its header. stat and lstat retain handles during resolution to reuse information within a query. The observed path does not share general metadata across lstat calls. The filesystem cache stores volume capabilities and still queries volume identity before lookup. [mount.cc#L520-L551](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/mount.cc#L520-L551) [path.h#L176-L177](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/local_includes/path.h#L176-L177) [disk_file.cc#L470-L544](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/fhandler/disk_file.cc#L470-L544) [syscalls.cc#L2053-L2081](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/syscalls.cc#L2053-L2081) [disk_file.cc#L270-L289](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/fhandler/disk_file.cc#L270-L289) [mount.cc#L234-L276](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/mount.cc#L234-L276)

## Nixspan implementation plan

The full prompt took 44.91 ms longer than WSL 2. Increasing unstaged changes from one file to 32 added 4.37 ms. A single file still took 8.04 ms. These measurements exclude MSYS2 and cannot separate ACL, volume and fixed command costs.

1. Hold Git, the index and files constant. Measure resolution, opens, metadata, volumes, ACLs, execute checks, daemon communication and module loading.
2. Share ns_file_mode() between C and Rust. Derive display bits from file type, read-only attributes and .exe rules. Avoid READ_CONTROL, retries and account queries solely for display.
3. Keep access enforcement, mounts, links, hard-link restrictions and private temporary files intact. Verify mkstemp mode 0600 and consistent stat results. Display bits cannot reconstruct ACLs.
4. Combine SYSTEM checks with metadata queries within a call. Omit volume queries only for known volumes. Preserve visibility of external changes.
5. Compare repeated, adjacent and missing paths on Nixspan, MSYS2 and WSL 2. Repeat one-file and 32-file runs over 30 warm samples. Measure all 11 Git commands and the full prompt before considering pipe reuse or directory buffering. [fs.c#L690](../src/fs.c#L690) [fs.rs#L95](../src/rust/posix/fs.rs#L95) [file-mode.h#L27](../src/core/file-mode.h#L27) [fs.c#L795](../src/fs.c#L795) [fs-test.c#L152-L175](../tests/fs-test.c#L152-L175) [fs.c#L972](../src/fs.c#L972) [fs.c#L582](../src/fs.c#L582)
