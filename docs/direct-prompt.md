# M variant prechecks for access(R_OK)

## Change to lookup order

L checks for missing paths before verifying read access through NtCreateFile. M can open recently successful paths directly for R_OK alone on known local volumes. Other cases follow L. The experiment leaves upstream code and the production runtime unchanged. [effective-prompt.md](effective-prompt.md)

After mount and path resolution, the anchor and UTF-16 path select one of 256 process-local bytes. An atomic store records success or clears the hint on failure. Collisions only change the next lookup order. Hints never authorize or deny access. [lookup.py](../tests/profile-libc/lookup.py)

## Permissions and resource limits

Read Length / 2 UTF-16 units and bound the index by the array length. Retain no names, data, permissions, pointers or handles. The implementation adds no heap allocation, IPC or shared memory. Windows checks each open with the existing access and sharing flags. access closes its handle before returning. Always check fopen independently because the file can change. [nf-ntifs-ntcreatefile](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-ntcreatefile)

Two processes synchronize through a pipe. After two successful checks, revoke access, lock, delete or replace the file. Expect EACCES, EBUSY, ENOENT or replacement content B followed by EOF. Repeat each case eight times and check handles, allocations and descriptors. [access.py](../tests/profile-libc/access.py)

## MINI Windows VM

Windows Clang relinked K, L and M with identical upstream objects. Fish 4.9.3, Git 2.56.1 and default OMF retained .git/config. The optional files were system, global and XDG configs. Rotate all three positions, warm up twice and measure both prompts ten times after ls -la. Report the median and 29th sorted value of 30 observations. [effective-prompt.md](effective-prompt.md)

| tracked | config | K P50 / P95 ms | L P50 / P95 ms | M P50 / P95 ms | M reduction vs L P50 |
| ---: | --- | ---: | ---: | ---: | ---: |
| 32 | missing | 52.566 / 82.02 | 55.776 / 85.47 | 57.185 / 93.73 | -2.53% |
| 32 | present | 68.724 / 107.91 | 70.225 / 106.74 | 67.177 / 106.09 | 4.34% |
| 1,000 | missing | 52.470 / 89.13 | 52.041 / 93.01 | 51.931 / 91.34 | 0.21% |
| 1,000 | present | 64.944 / 68.38 | 64.736 / 67.45 | 64.532 / 68.52 | 0.32% |
| 10,000 | missing | 104.798 / 146.30 | 102.050 / 124.80 | 101.751 / 129.67 | 0.29% |
| 10,000 | present | 114.704 / 117.78 | 115.004 / 121.68 | 114.205 / 118.36 | 0.69% |

The 540 samples varied substantially. With all configs present, M beat L in two rounds out of three per group. Overall gains were inconsistent. [direct-times.csv](direct-times.csv)

### Isolated libc tests

Six rounds covered all execution orders. Each variant used five warmup batches and 30 measured batches of 16 operations. Values show median microseconds per operation. Paired tests close the stream without reading it. [direct-exe.csv](direct-exe.csv)

| operation | K | L | M | M reduction vs L |
| --- | ---: | ---: | ---: | ---: |
| repeated on the same file R_OK | 137.050 | 137.922 | 125.322 | 9.14% |
| repeated on the same file R_OK plus fopen | 262.316 | 262.709 | 250.047 | 4.82% |
| missing R_OK | 5.934 | 5.934 | 6.350 | -7.00% |

### NT API counts

Thirty traces per group covered five Git commands and date on 32 files. The table reports calls per prompt. [direct-counts.csv](direct-counts.csv)

| config | variant | NtCreateFile | NtOpenFile | NtQueryInformationByName |
| --- | --- | ---: | ---: | ---: |
| missing | K, L | 86 | 11 | 287 |
| missing | M | 86 | 11 | 284 |
| present | K, L | 164 | 11 | 273 |
| present | M | 164 | 11 | 261 |

All variants opened the three config paths 39 times through access and 39 through fopen. M reduced access name queries from 39 to 30. Other paths saved three queries. The two opens remain separate.

### Verification scope

K, L and M passed 32 cross-process changes and 128 ACL, sharing, link and resource rounds. M also passed 128 path rounds, 96 EA changes, WSL2 ownership and mode checks and Git chmod tests. All 35 idle samples showed 92 handles. Temporary repos and configs were removed.

Six per-session Rust tests passed. Both worker checks denied sensitive process access through AccessCheck. Tests read no other process memory. Both modes later failed the NX_HIT assertion after cancellation at line 84. The pool remained unchanged. [pool-win.c#L68](../tests/lifecycle/pool-win.c#L68) [process-security-and-access-rights](https://learn.microsoft.com/en-us/windows/win32/procthread/process-security-and-access-rights)

These checks exclude the Fish shared nxpool. The earlier parent-access concern remains unverified. M adds no cross-process read mechanism. These results cannot establish system-wide process isolation. [security-rewise.md](security-rewise.md)

### Reproduction

Use the L build environment and rebuild tK and tL as shown.

```bat
set "NX_ABC_TAGS=K L M tK tL tM"
call llvm.cmd profile-abc
python -B tests\profile-libc\effective.py --direct --trace
python -B tests\profile-libc\effective.py --direct
python -B tests\profile-libc\access.py --direct
python -B tests\profile-libc\effective-report.py --direct
python -B tests\profile-libc\check-ea.py --direct --paths
call llvm.cmd worker-pool
```
