# Variant L access checks and EffectiveAccess

L adds an F_OK fast path to the isolated K libc. Production code, nxworker and upstream sources remain unchanged. [access-prompt.md](access-prompt.md)

## Why opens remain necessary

The MINI probe compared FileStatLxInformation from NtQueryInformationByName with NtCreateFile on the same NTFS file. Windows build 26100 required FILE_READ_ATTRIBUTES and SYNCHRONIZE for all three opens. R_OK adds FILE_READ_DATA and W_OK adds FILE_WRITE_DATA. The table reports open results. [effective-probe.py](../tests/profile-libc/effective-probe.py)

| condition | EffectiveAccess | F_OK | R_OK | W_OK |
| --- | --- | --- | --- | --- |
| regular file | 0x1f01ff | success | success | success |
| exclusive open | 0x1f01ff | success | C0000043 | C0000043 |
| ACL denies data reads and writes | 0x1f01fc | success | C0000022 | C0000022 |
| ACL denies attribute reads | 0x1f017f | success | success | success |
| ACL denies synchronization | 0xf01ff | C0000022 | C0000022 | C0000022 |

Exclusive access causes STATUS_SHARING_VIOLATION for read and write opens. EffectiveAccess alone cannot predict sharing conflicts or synchronization failures.

Only confirmed local volumes qualify for the H by-name F_OK path. Read and write checks still perform real opens.

## Windows measurements

Windows Clang linked isolated J, K and L runtimes against the same upstream objects.

Both groups retain .git/config and the tracking branch. Only the complete group supplies system, global and XDG configuration files.

Rotate positions across three rounds. Each round includes two warmups and ten timed prompt renders after ls -la. [effective-times.csv](effective-times.csv)

| tracked | config | J P50 / P95 ms | K P50 / P95 ms | L P50 / P95 ms | L P50 reduction vs K |
| ---: | --- | ---: | ---: | ---: | ---: |
| 32 | missing | 56.264 / 83.79 | 53.352 / 83.98 | 50.718 / 82.05 | 4.94% |
| 32 | present | 61.081 / 104.41 | 61.194 / 104.99 | 61.339 / 104.28 | -0.24% |
| 1,000 | missing | 55.470 / 94.24 | 53.933 / 88.87 | 52.813 / 58.46 | 2.08% |
| 1,000 | present | 64.657 / 68.74 | 65.800 / 69.42 | 66.152 / 111.06 | -0.54% |
| 10,000 | missing | 104.203 / 148.42 | 102.412 / 143.76 | 102.331 / 124.44 | 0.08% |
| 10,000 | present | 114.921 / 119.88 | 114.988 / 120.19 | 115.812 / 122.33 | -0.72% |

## Costs of successful opens

The separate access test used six permutations. Each round included 30 batches of 16 operations per variant. [effective-exe.csv](effective-exe.csv)

| regular file | J | K | L |
| --- | ---: | ---: | ---: |
| present F_OK | 113.237 | 123.263 | 5.253 |
| present R_OK | 125.628 | 135.006 | 136.209 |
| missing F_OK | 33.472 | 5.753 | 5.703 |
| missing R_OK | 36.200 | 5.978 | 5.872 |

Thirty traces on 32 files counted calls per prompt from five Git commands and date. [effective-counts.csv](effective-counts.csv)

| config | variant | success | failure | NtQueryInformationByName | R_OK | F_OK |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| missing | J | 77 | 60 | 238 | 49 | 0 |
| missing | K, L | 77 | 20 | 287 | 9 | 0 |
| present | J | 155 | 21 | 224 | 49 | 0 |
| present | K, L | 155 | 20 | 273 | 48 | 0 |

With all three config files present, each variant issued 39 access(R_OK) checks for those files. Read checks still require handles.

J, K and L passed 128 rounds covering ACLs, exclusive access across processes, links and resource use.

## Reproduction

Reuse the K Windows Clang environment and upstream objects.

```bat
set "NX_ABC_TAGS=J K L tJ tK tL"
call llvm.cmd profile-abc
python -B tests\profile-libc\effective-probe.py
python -B tests\profile-libc\access.py --effective
python -B tests\profile-libc\check-ea.py --effective --paths
python -B tests\profile-libc\effective.py
python -B tests\profile-libc\effective.py --trace
python -B tests\profile-libc\effective-report.py
```
