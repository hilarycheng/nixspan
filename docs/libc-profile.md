# Profiling libc in Fish, ls and OMF

MINI used Fish 4.9.3, default OMF, Git 2.56.1 and GNU ls 9.7 on clean nxbranch with 32 tracked files. Each group used five warmups and 30 measurements. Values show P50 of per-round totals. [libc-profile.csv](libc-profile.csv)

## Output waits dominate ls

Fish measured 56.04 ms for ls -la. The instrumented module took 54.02 ms and issued 1,300 direct NT calls.

| ls path | calls | total time | nested Nt calls |
| --- | ---: | ---: | ---: |
| fwrite | 282 | 46.426 ms | 1,128 |
| write | 282 | 46.397 ms | 1,128 |
| lstat | 35 | 6.524 ms | 141 |
| readdir | 36 | 0.054 ms | 3 |
| getpwuid | 1 | 0.351 µs | 0 |
| getgrgid | 1 | 0.060 µs | 0 |

The 282 reply waits totaled 39.96 ms. Guard waits took 0.11 ms and NtSetEvent took 6.11 ms. Redirection through Fish still cost 49.30 ms against 55.57 ms for ordinary output. [io.c](../src/io.c) [tty.c](../src/tty.c)

An uninstrumented comparison reused the same ls objects. Buffering reduced 54.89 ms to 10.81 ms. The median paired difference was 43.71 ms. [execution-performance.md#stdout-buffering](execution-performance.md#stdout-buffering)

## OMF prompt

Fish measured 71.86 ms for both prompts.

| command | Fish timing | Native module | direct Nt calls |
| --- | ---: | ---: | ---: |
| git symbolic-ref | 8.90 ms | 5.48 ms | 148 |
| git rev-parse | 7.21 ms | 3.77 ms | 109 |
| git diff-index | 11.87 ms | 8.69 ms | 236 |
| git diff | 14.03 ms | 10.48 ms | 244 |
| git rev-list | 15.42 ms | 11.96 ms | 316 |
| date | 4.82 ms | 2.22 ms | 56 |

The six modules took 42.60 ms and issued 1,109 direct NT calls. Investigate metadata and header reads separately. [fs.c](../src/fs.c)

## Reading the CSV

[listing] and [prompt] separate the two workloads. Nested times overlap. Only calls passing through probes appear separately. The main thread ran on the second vCPU. A fenced cycle counter used Windows performance counter calibration. Measurements include waits and instrumentation. For very short calls, prefer counts.

## Reproducing on Windows

Reuse build/newinstall, build/clang, build/git/git-2.56.1, the cross SDK, GNU utility objects and Python 3.12. Create home/case-io/repo with entry0 through entry31. Provide clang, llvm-ar, python and python3.

```cmd
call llvm.cmd profile-libc
python -B tests\profile-libc\measure.py
```

build.sh instruments and relinks tools under build/trace7. Use a fresh directory per version. measure.py checks theme, Git state, filenames, branch and all seven module records. Output goes to build/trace7/profile.csv. Raw traces contain arguments. Use fixed commands in an isolated directory. [build.sh](../tests/profile-libc/build.sh) [measure.py](../tests/profile-libc/measure.py)
