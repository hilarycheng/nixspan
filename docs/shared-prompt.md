# Shared memory and the Git prompt in G

G retains F script and chmod behavior. Fish creates a 4 KiB mapping on the first command. Native processes map on demand, close the section handle and unmap on exit. Fish closes its own handle at exit. The prototype uses a fixed SSH session 0 name. Run groups sequentially. Clients fall back to F when mapping fails. [lazy-prompt.md](lazy-prompt.md)

## Avoiding stale values

A 64-bit generation and 511 slots occupy one page. Fingerprints combine volume serial, file ID and creation time. Record only missing NIXSPAN.MODE entries. Successful EA writes atomically invalidate the generation. External writers cannot update it. Recheck FileEaInformation on the same handle for each hit.

## MINI Windows VM

Fish 4.9.3, default OMF and Git 2.56.1 used clean nxbranch with 32 files. Rotate four builds across eight rounds. Each group used five warmups and 30 measured samples for 960 total. Report median round percentiles. [shared-times.csv](shared-times.csv) [shared-profile.csv](shared-profile.csv)

| variant | P50 ms | P95 ms | NtQueryEaFile | EaSize checks | NtReadFile | direct NT calls |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| D | 51.32 | 74.17 | 9 | 0 | 65 | 876 |
| E | 62.48 | 70.13 | 56 | 0 | 121 | 1,097 |
| F | 57.01 | 70.15 | 56 | 0 | 65 | 1,037 |
| G | 56.93 | 70.96 | 3 | 53 | 65 | 1,057 |

G was 10.94% slower than D, 8.88% faster than E and 0.13% faster than F. G beat F in only three rounds. D risks stale cross-process results. Keep F as the baseline.

Thirty profiling runs counted five Git modules and date. G replaced 53 EA reads with 53 EaSize queries. Each Git process added open, map, close and unmap calls. Both G and F issued 184 NtCreateFile calls and no stat-related NtReadFile calls.

## Verification

Prepare the F environment with Native Bash and D, E and F profiling builds. [lazy-prompt.md](lazy-prompt.md)

```cmd
set "NX_ABC_TAGS=G pG"
call llvm.cmd profile-abc
python -B tests\profile-libc\lazy-exec.py --shared
python -B tests\profile-libc\check-ea.py --shared
python -B tests\profile-libc\abc-profile.py --shared
python -B tests\profile-libc\abc.py --shared
```

Both legacy scripts ran before chmod -x, returned 126 afterward and ran again after +x. A separate client observed eight generation changes. The mapping expired after the final client exited. Check 96 external EA updates and 128 chmod rounds for handles, descriptors and live allocations. All 35 idle samples showed 93 handles with the mapping active.
