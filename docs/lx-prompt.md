# Reading $LXMOD with FileStatLxInformation in H

H builds on F and reads Linux mode metadata in the isolated Nixspan runtime. [lazy-prompt.md](lazy-prompt.md) [ns-ntifs-_file_stat_lx_information](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/ns-ntifs-_file_stat_lx_information)

## Windows measurements

MINI ran Windows build 26100 with Fish 4.9.3, default OMF and Git 2.56.1. Rotate the first variant each round. Use five warmups and 30 measurements of both prompts after ls -la. [lx-times.csv](lx-times.csv) [lx-profile.csv](lx-profile.csv)

| variant | P50 ms | P95 ms | H P50 improvement | NtCreateFile | NtQueryEaFile | direct NT calls |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| D | 51.83 | 70.56 | 2.56% | 137 | 9 | 876 |
| F | 57.69 | 70.08 | 12.46% | 184 | 56 | 1,037 |
| G | 57.92 | 70.04 | 12.80% | 184 | 3 | 1,057 |
| H | 50.51 | 72.16 | — | 137 | 0 | 840 |

H saved 7.19 ms against F and had the lowest P50 in all eight rounds. Median P95 increased by 2.08 ms.

Thirty separate profiling runs counted five Git commands and date. Aggregate stat, lstat and fstat P50 fell from 11.67 to 5.60 ms. Each variant issued 65 NtReadFile calls. pH rejects content reads beneath stat, lstat, fstatat or fstat.

## Permissions and limits

Known local paths can fetch metadata and LxMode together. First lookups, special paths and descriptors may require other operations. Class 70 requires FILE_READ_EA. Directory anchors and locked PE handles can use Class 68. Close any reopened handles. chmod preserves file type and writes only the four-byte $LXMOD. Attempt rollback if Windows attribute updates fail.

## Verification

A writer held its handle across 96 creates, replacements and removals. WSL 2 NxBench mounted DrvFs with metadata in a private namespace. Verify mode changes in both directions while retaining ownership. Legacy sh and env bash scripts ran, returned 126 after -x and ran again after +x. Check handles, descriptors and live allocations over 128 chmod rounds and 96 external changes. Each of 35 idle Fish samples showed 92 handles.

## Reproduction

Prepare the F Windows build and corresponding D, F and G profiling builds.

```cmd
set "NX_ABC_TAGS=H pH"
call llvm.cmd profile-abc
rem Relink Native Bash against build/abc-H/sysroot before running the execution tests.
python -B tests\profile-libc\lazy-exec.py --lx
python -B tests\profile-libc\check-ea.py --lx
python -B tests\profile-libc\abc-profile.py --lx
python -B tests\profile-libc\abc.py --lx
```
