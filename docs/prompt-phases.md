# Command timings in Fish with OMF

MINI used baseline 9dbe80e, Fish 4.9.3, default OMF and Git 2.56.1. Five warmups preceded 30 measurements. Each column reports its own P50 in milliseconds. [prompt-phases.csv](prompt-phases.csv)

| command | spawn to status collection | claim worker | load DLL | main | exit to monitor notification |
| --- | ---: | ---: | ---: | ---: | ---: |
| git symbolic-ref --short HEAD | 7.67 | 0.98 | 0.51 | 4.03 | 0.93 |
| git rev-parse --is-inside-git-dir | 6.11 | 1.02 | 0.49 | 2.38 | 0.99 |
| git diff-index --cached --quiet HEAD -- | 10.76 | 0.84 | 0.53 | 7.05 | 1.03 |
| git diff --no-ext-diff --quiet --exit-code | 12.77 | 0.95 | 0.50 | 9.02 | 0.94 |
| git rev-list --count --left-right @{upstream}...HEAD | 13.50 | 1.02 | 0.49 | 9.56 | 0.97 |
| date +%H:%M:%S | 3.82 | 1.02 | 0.45 | 0.09 | 0.78 |

NXLS0 to NXEND measured 62.61 ms for both prompts against 60.94 ms previously without probes. Five Git commands took 51.13 ms and reached 54.98 ms including date. Subtracting six elapsed times per round left a median 7.71 ms.

## Reading the CSV

Use a common Windows performance counter. Phase intervals can overlap. Compute totals per round before taking medians. The complete CSV includes ls separately.

## Priorities

Git diff issued 45 lstat calls totaling 6.81 ms. Separate shebang reads from metadata. Git rev-list issued 42 lstat, 21 stat and 21 open calls. Separate ref and object lookups. Six claims took 5.74 ms including 0.64 ms connecting. Measure authentication, worker waits and handle transfer. Six terminations took 5.86 ms. Separate Windows teardown from monitor scheduling. Startup phases totaled 1.18, 0.09 and 0.10 ms. [libc-profile-stat.csv](libc-profile-stat.csv)

## Reproduction

Reuse the libc profiling environment. Build Fish with the instrumented backend. Place fish-shell.lib and pcre2-32.lib under build/fish/flowwork. [libc-profile.md](libc-profile.md)

```cmd
call llvm.cmd profile-prompt
python -B tests\profile-prompt\measure.py
```

Use a fresh build/flow for each baseline. Keep the private mailbox and instrumented module entry points together.
