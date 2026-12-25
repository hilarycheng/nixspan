# Legacy scripts and cross-process EA updates

E uses D as its control. It rereads NIXSPAN.MODE on every query. Without an EA, read three bytes and parse up to 256 bytes for #! scripts. Explicit zero overrides the shebang. One grants the owner execute bit. Reopening the file object preserves the caller offset. The relinked Fish host respects zero and retains existing .exe rules. [ea-prompt.md](ea-prompt.md)

chmod -x removes NIXSPAN.MODE only after ruling out a supported script. Otherwise it must preserve an explicit denial.

## MINI Windows VM

The MINI benchmark used Fish 4.9.3, default OMF, Git 2.56.1 and 32 tracked files. [compat-times.csv](compat-times.csv)

| group | P50 ms | P95 ms | EA reads | NtReadFile | direct Nt calls |
| --- | ---: | ---: | ---: | ---: | ---: |
| D | 51.13 | 73.20 | 9 | 65 | 876 |
| E | 61.90 | 70.57 | 56 | 121 | 1,097 |

E added 10.76 ms to P50, about 21%. P95 varied more. Several changes contributed to this comparison. [compat-profile.csv](compat-profile.csv)

## Verification and limits

The original EA checks passed 128 rounds. Git detected changes to one and 32 files. Cross-process tests cover completed updates only. Concurrent chmod and exec can still race.

Reuse the Windows inputs and installation for D.

```cmd
set "NX_ABC_TAGS=E pE"
call llvm.cmd profile-abc
python -B tests\profile-libc\check-ea.py --compat
python -B tests\profile-libc\abc-profile.py --compat
python -B tests\profile-libc\abc.py --compat
```
