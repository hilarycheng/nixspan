# Windows execution benchmarks

Current acceptance criteria for lightweight interactive latency, heavy Git
operations, stress checks and installed `nxpool` upgrade identity are defined
in [performance-acceptance.md](performance-acceptance.md). The historical
measurements below retain their original methods and do not establish
acceptance under the current criteria.

MINI ran Windows x64 with four vCPUs and 4 GiB RAM. The baseline was 98ce63e. Both variants used Clang 23.1.8 and identical Git 2.56.1 objects. Each linked its own runtime and built its daemon and worker.

## Git queries

Run nxpool prompt --timing for 11 commands. Both repositories contain 32 identical tracked files. [git-queries.h](../src/core/git-queries.h)

Run baseline, modified, modified and baseline in order. Each block includes three warmups and 15 observations, for 30 samples per build.

| timing scope | baseline P50 | modified P50 | baseline P95 | modified P95 |
| --- | ---: | ---: | ---: | ---: |
| daemon connection through all 11 results | 94.55 ms | 88.66 ms | 98.28 ms | 93.03 ms |
| including CLI launch and exit | 124.81 ms | 119.37 ms | 131.34 ms | 128.23 ms |

## Warm workers and POSIX APIs

Follow the warm-worker procedure. Each of three runs uses five warmups and 101 samples. Report the median of the three P50 values. [README.md#warm-worker-timing](../tests/README.md#warm-worker-timing)

| workload | baseline | modified |
| --- | ---: | ---: |
| 8 variables, worker ready to empty command exit | 1.081 ms | 1.048 ms |
| 128 variables, binding only | 239.7 µs | 145.0 µs |
| 128 variables, worker ready to empty command exit | 1.226 ms | 1.061 ms |
| 128 variables, worker ready to  I/O command exit | 21.80 ms | 13.96 ms |
| same text file, per stat | 312.88 µs | 199.67 µs |
| same text file, per lstat | 310.92 µs | 195.53 µs |
| fgets, one 1 KiB line from a pipe | 248.2 µs | 17.2 µs |

Environment validation uses an offset table to find duplicate names. Resolve hash collisions by comparing names.

## Standalone processes

Use the runner descriptor and process benchmarks to measure independent launches.

| workload | baseline | modified |
| --- | ---: | ---: |
| nsh external command | 13.04 ms | 13.38 ms |
| nsh pipeline | 17.47 ms | 17.90 ms |
| fork + execve + wait | 11.48 ms | 11.70 ms |
| fork + execvp + wait | 11.45 ms | 11.58 ms |

The four medians rose by about 1.2% to 2.6%. Individual rounds varied in both directions. [phases.c](../tests/phases.c)

## POSIX directories and libc reads

The baseline was 7be3d0f. Both variants used Clang 23.1.8 on the same Windows VM.

### Listing untracked files with Git

Link identical Git 2.56.1 objects with each Nixspan libc. Run four warmups and 31 measurements per round for 93 observations per build.

| Git list 2,048 files | baseline | modified |
| --- | ---: | ---: |
| P50 | 20.81 ms | 12.75 ms |
| P95 | 23.94 ms | 14.91 ms |

### API and process benchmarks

Each round uses five warmups and 101 measurements. The table reports median P50 values across three rounds. [io-bench.c](../tests/io-bench.c)

| workload | baseline | modified |
| --- | ---: | ---: |
| open directory, scan 192 files and close | 761.3 µs | 202.7 µs |
| 256 ftell calls with buffered input | 103.0 µs | 57.7 µs |
| read 4 KiB without buffering | 10,097.7 µs | 16.5 µs |
| nsh external command | 11.51 ms | 11.61 ms |
| nsh pipeline | 15.61 ms | 15.60 ms |
| fork + execve + wait | 9.91 ms | 9.93 ms |
| fork + execvp + wait | 9.80 ms | 9.89 ms |

readdir reads multiple entries into a 4 KiB buffer. Each open DIR costs about 3.4 KiB more.

Ordinary process P50 values differed by less than 1%. The results show no consistent acceleration.

## Fish 4.9.3 + Oh My Fish default theme

Linux used isolated Fish 4.9.3, OMF, HOME and XDG directories with GNU ls 9.4 and Git 2.43.0. Nixspan used GNU ls 9.7 and Git 2.56.1.

Each platform ran three rounds with five warmups and 30 measurements per round. Compare the median round P50.

| workload | Linux | Nixspan |
| --- | ---: | ---: |
| ls -la | 3.79 ms | 56.66 ms |
| OMF left and right prompt | 13.64 ms | 68.76 ms |
| end to end | 17.51 ms | 125.81 ms |

End-to-end P50 values were 17.51, 18.90 and 13.03 ms on Linux. Nixspan measured 125.37, 125.81 and 125.84 ms.

### Clean Windows build and installation

MINI rebuilt commit 6772ddd in a fresh directory. Components included the SDK, runtime, daemon, worker, Fish, PCRE2, Git, HTTP helper and 70 utilities. The build also compiled zlib 1.3.1, OpenSSL 3.6.3 and libcurl 8.24.0.

Keep the Linux data and measurement method. Each Windows round uses five warmups and 30 observations.

| workload | Linux P50 | Windows round 1 P50 | round 2 | round 3 | Windows P50 | Windows P95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| ls -la | 3.79 | 55.13 | 56.44 | 56.84 | 56.44 | 58.81 |
| OMF left and right prompt | 13.64 | 67.13 | 68.01 | 67.51 | 67.51 | 70.69 |
| end to end | 17.51 | 122.66 | 123.23 | 124.19 | 123.23 | 127.71 |

End-to-end P50 was 7.04 times the Linux value and about 2.1% below the earlier Windows result.

### stdout buffering

Nixspan libc selects default buffering on first I/O. Terminals use line buffering.

MINI rebuilt from source using Clang in a new directory. Each uninstrumented round used a new session, five warmups and 30 measurements.

| workload | before P50 | after P50 | before P95 | after P95 |
| --- | ---: | ---: | ---: | ---: |
| ls -la | 56.88 | 11.02 | 59.37 | 11.98 |
| OMF left and right prompt | 67.57 | 67.11 | 70.80 | 69.53 |
| end to end | 124.43 | 78.02 | 126.65 | 81.22 |

End-to-end P50 fell 37.3%. The largest change came from ls -la, with round medians of 10.80, 11.05 and 11.02 ms.

Thirty profiling runs showed 282 fwrite calls per listing. Buffering reduced write calls from 282 to one and direct NT calls from 1,300 to 176. The 35 listing lstat calls took 6.51 ms at P50. Five Git commands and date used 138 lstat calls totaling 16.98 ms. [libc-profile.md](libc-profile.md) [libc-profile-buffered.csv](libc-profile-buffered.csv)

### Git prompt metadata queries

The Windows baseline e548976 already includes stdout buffering.

With a known local volume ID, libc can query metadata by name. Header-dependent checks can still require a second operation.

Each build ran three rounds with five warmups and 30 observations. Times use milliseconds. Percentages use unrounded Windows P50 values.

| workload | Linux P50 | before P50 | after P50 | P50 reduction | before P95 | after P95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| ls -la | 3.79 | 10.93 | 10.81 | 1.1% | 12.17 | 13.28 |
| OMF left and right prompt | 13.64 | 66.34 | 60.94 | 8.1% | 72.68 | 64.80 |
| end to end | 17.51 | 77.36 | 71.65 | 7.4% | 84.85 | 75.54 |

Prompt P50 values were 60.97, 60.94 and 60.58 ms. The second P95 reached 78.19 ms. Listing P50 barely changed while P95 rose 1.11 ms. Direct listing calls increased from 176 to 179.

Compare the separate libc profiles for buffered output and metadata lookups. [libc-profile-buffered.csv](libc-profile-buffered.csv) [libc-profile-stat.csv](libc-profile-stat.csv)

| API | before | after |
| --- | ---: | ---: |
| NtCreateFile | 299 | 215 |
| NtQueryInformationFile | 213 | 168 |
| NtClose | 180 | 135 |
| NtQueryInformationByName | 0 | 108 |
| all Nt API | 1,080 | 1,014 |

The 138 lstat calls used 345 nested NT calls instead of 391. Cumulative P50 fell from 16.98 to 12.98 ms.

## 087 · Fish + OMF Git prompt

The Windows VM installed tools through pacman on Base 087. Each theme used three warmups and 21 measurements. Times use milliseconds.

| Tracked files | default P50 | default P90 | bobthefish P50 | bobthefish P90 |
|---:|---:|---:|---:|---:|
| 32 | 66.084 | 67.696 | 129.584 | 133.445 |
| 1,000 | 252.498 | 257.727 | 320.705 | 328.429 |
| 10,000 | 2,087.291 | 2,123.905 | 2,121.410 | 2,226.739 |

Fish --profile recorded prompt functions within a shared measurement function.

Run the following commands in a separate full installation on the Windows builder.

```cmd
python -B tests/lifecycle/prompt_render.py build/pooltest-base-087 --files 32 1000 10000 --rounds 21
```
