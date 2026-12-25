# Windows execution benchmarks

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
