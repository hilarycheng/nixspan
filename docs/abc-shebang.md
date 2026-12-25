# Shebang costs in the Git prompt

MINI ran Fish 4.9.3, the default OMF theme and Git 2.56.1 on Windows. Each variant used a clean nxbranch copy with 32 tracked files. After ls -la, NXLS0 to NXEND measured both prompts. Each round used five warmups and 30 samples. The orders were ABCM, BCMA and CMAB, with M for MSYS2. Results show median round percentiles in milliseconds across 360 samples. [abc-times.csv](abc-times.csv)

| variant | round 1 P50 | round 2 | round 3 | P50 | P95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| A original 256 bytes | 60.63 | 61.00 | 60.75 | 60.75 | 71.06 |
| B first read 3 bytes | 59.36 | 59.63 | 60.37 | 59.63 | 64.42 |
| C disable script detection in stat | 49.82 | 50.23 | 51.14 | 50.23 | 64.25 |
| MSYS2 | 292.53 | 289.32 | 290.83 | 290.83 | 316.54 |

B saved 1.12 ms (1.9%) over A. A #! match triggers another read of up to 256 bytes from offset zero. C removes script detection from stat and changes permission reporting.

## Separating metadata and script detection

A separate 30-run trace summed five Git commands and date before taking medians. [abc-profile.csv](abc-profile.csv)

| variant | stat + lstat | excluding script_mode | script_mode | Header reads | NtCreateFile | NtClose | direct Nt calls |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| A | 15.80 | 12.66 | 3.14 | 47 | 215 | 135 | 1,014 |
| B | 14.67 | 12.57 | 2.11 | 47 | 215 | 135 | 1,014 |
| C | 5.27 | 5.27 | <0.01 | 0 | 137 | 78 | 840 |

Subtracting script_mode still includes opening and closing handles for header reads. Removing the probe also avoids those operations.

## Verification and reproduction

A separate repository copy exercised five scripts with index mode 100644. Check executable-bit changes when comparing variants.

Use the Windows environment from the libc profiler. [libc-profile.md](libc-profile.md)

```cmd
call llvm.cmd profile-abc
python -B tests\profile-libc\abc.py
python -B tests\profile-libc\abc-profile.py
```

Apply variants only to the source copies under build/abc-*. Keep the installed runtime unchanged.
