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

## How MSYS2 handles lookups

MSYS2 runtime 3.6.12 [keeps the handle](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/syscalls.cc#L2075-L2081) during path resolution.
Its [stat implementation](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/fhandler/disk_file.cc#L270-L289) can reuse file information collected during that lookup.
The [filesystem cache](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/mount.cc#L234-L276) stores volume capabilities and still queries volume identity before a cache hit.
These paths show no general cache of file metadata across separate `lstat()` calls.

## Next steps for Nixspan

1. Compare repeated, distinct, and missing paths across Nixspan, MSYS2, and WSL 2. Separate fixed command costs from per-file costs.
2. Profile handle acquisition, volume queries, and permission checks in [the POSIX runtime](../src/fs.c#L972). Keep Git unchanged.
3. Reuse metadata within a lookup where possible. Only skip volume queries when the runtime already knows the file's volume.
4. Explore directory buffers for sibling files. Preserve symlink handling, permissions, and visibility of external changes.
