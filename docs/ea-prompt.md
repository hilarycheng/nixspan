# Using NTFS EaSize to reduce Git prompt EA queries

MINI ran Fish 4.9.3, default OMF and Git 2.56.1 on clean nxbranch with 32 files. D0 and D used isolated builds under build/abc-*. Rotate the first group over five rounds. Each round uses five warmups and 30 measurements of both prompts after ls. Results show median round percentiles across 750 samples. [abc-shebang.md](abc-shebang.md) [ea-times.csv](ea-times.csv)

| variant | P50 ms | P95 ms | direct Nt calls | EA reads | directory queries |
| --- | ---: | ---: | ---: | ---: | ---: |
| A original 256-byte probe | 60.56 | 70.54 | 1,014 | 0 | 8 |
| B first read 3 bytes | 60.14 | 69.94 | 1,014 | 0 | 8 |
| C disable script detection in stat | 50.50 | 64.74 | 840 | 0 | 8 |
| D0 read directly EA | 55.98 | 68.65 | 1,037 | 56 | 8 |
| D first query EaSize | 51.32 | 68.89 | 876 | 9 | 17 |

Separate probes counted direct NT calls from five Git commands and date over 30 rounds. Git diff reduced EA reads from 34 to one. [ea-profile.csv](ea-profile.csv)

## Implementation scope

One byte of NIXSPAN.MODE records owner execute. Missing EAs imply zero. Legacy scripts lose automatic +x reporting. Existing .exe and Fish execution rules remain. D0 opens handles for EA checks. D scans up to eight parent directories per process, reading only the first 16 KiB each. It retains up to 128 zero-size hints. Each check compares anchor, file ID, creation and change times. Mismatches, exhausted budgets and unreadable directories trigger handle queries. No directory handles persist. This prototype needs extra EA permissions and can miss external updates.

## Verification

Use the Windows libc profiling environment. [libc-profile.md](libc-profile.md)

```cmd
call llvm.cmd profile-abc
python -B tests\profile-libc\check-ea.py
python -B tests\profile-libc\abc-profile.py
python -B tests\profile-libc\abc.py
```

The ea-check test repeats chmod and metadata operations 128 times in one process. Git checks cover one and 32 mode changes. Preserve unrelated EAs and check resources after each run.
