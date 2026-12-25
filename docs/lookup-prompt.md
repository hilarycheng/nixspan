# Repeated opens and missing paths in H

H, I and J use identical Git 2.56.1 objects, Fish 4.9.3 and default OMF. Only isolated libc builds and instrumentation change. [lx-prompt.md](lx-prompt.md)

## Windows timings

MINI used clean nxbranch with 32 tracked files. Measure both prompts after ls -la. Eight alternating H and I rounds yielded 480 samples. P50 fell from 50.77 to 49.39 ms. Six rotating rounds with J yielded 540 uninstrumented samples. [lookup-times.csv](lookup-times.csv) [probe-times.csv](probe-times.csv)

| variant | P50 ms | P95 ms | P50 reduction vs H |
| --- | ---: | ---: | ---: |
| H | 50.93 | 67.43 | — |
| I | 49.68 | 61.98 | 2.45% |
| J | 47.27 | 54.43 | 7.18% |

J had the lowest P50 in all six rounds. It saved 3.66 ms over H and 4.85% against I.

## Per-call traces

Collect 30 observations each for tH, tI and tJ. Keep probe data separate from wall timings.

The trace files record lookup paths and status per variant. [lookup-H.csv](lookup-H.csv) [lookup-I.csv](lookup-I.csv) [lookup-J.csv](lookup-J.csv)

| per prompt | H | I | J |
| --- | ---: | ---: | ---: |
| NtCreateFile | 137 | 126 | 126 |
| NtOpenFile | 101 | 76 | 11 |
| NtQueryInformationByName | 173 | 173 | 238 |
| total calls | 411 | 375 | 375 |
| successful opens | 77 | 77 | 77 |
| failed opens | 161 | 125 | 60 |

Call order, paths and results matched across 30 runs at each site. Compare successful calls separately from misses.

| command | H | I | J |
| --- | ---: | ---: | ---: |
| git symbolic-ref | 31 | 29 | 24 |
| git rev-parse | 18 | 18 | 16 |
| git diff-index | 61 | 54 | 40 |
| git diff | 20 | 20 | 18 |
| git rev-list | 107 | 80 | 38 |
| date | 1 | 1 | 1 |

## Implementation changes

H retries packed-refs after STATUS_OBJECT_NAME_NOT_FOUND before trying .exe. I checks .exe first and rechecks the original on a hit. This preserves precedence and saves 25 failed NtOpenFile calls per prompt. J uses NtQueryInformationByName for parents and executable candidates. Only definite name and path misses qualify. Resolve links as before. Open handles for ambiguous results, existing objects and permission errors.

J still checks packed-refs.exe 25 times. Workloads with many real links or executable hits may incur additional queries.

## Verification and reproduction

Each build ran 128 path-check rounds including consecutive Nixspan links, missing parents and executable precedence.

Prepare the original H Windows Clang environment. Run in an isolated VM directory.

```cmd
set "NX_ABC_TAGS=H I J tH tI tJ"
call llvm.cmd profile-abc
python -B tests\profile-libc\check-ea.py --lx --paths
python -B tests\profile-libc\check-ea.py --lookup --paths
python -B tests\profile-libc\check-ea.py --probe --paths
python -B tests\profile-libc\paths.py H
python -B tests\profile-libc\paths.py I
python -B tests\profile-libc\paths.py J
python -B tests\profile-libc\abc.py --lookup
python -B tests\profile-libc\abc.py --probe
```
