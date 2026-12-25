# F defers shebang checks until execution

F combines the D owner execute bit with the E three-state EA reader. Only the private libc, Fish Rust backend and Win32 host change. Every lookup rereads the EA without retaining EaSize hints.

| regular file NIXSPAN.MODE | stat reports owner x | Native access(X_OK) | Fish run script |
| --- | --- | --- | --- |
| no EA | no | no | check header at spawn |
| 0 | no | no | deny |
| 1 | yes | subject to Windows permissions | verify format |

chmod -x must store zero. Removing the EA would reenable legacy fallback. Neither chmod nor stat reads script content. Existing .exe rules and special link decoding remain separate.

Fish uses X_OK before posix_spawn. The Rust backend admits ordinary candidates without EAs. Fish test -x plain succeeded, yet ./plain exited with 126. This difference can affect PATH selection.

## Windows measurements

MINI used Fish 4.9.3, default OMF, Git 2.56.1 and a clean 32-file repository. [lazy-times.csv](lazy-times.csv) [lazy-profile.csv](lazy-profile.csv)

| variant | P50 ms | P95 ms | NtQueryEaFile | NtReadFile | direct Nt calls |
| --- | ---: | ---: | ---: | ---: | ---: |
| D, EaSize hint | 51.26 | 68.90 | 9 | 65 | 876 |
| E, check legacy scripts on permission queries | 62.50 | 70.57 | 56 | 121 | 1,097 |
| F, check legacy scripts at execution | 57.28 | 72.47 | 56 | 65 | 1,037 |

F saved 5.22 ms against E and added 6.02 ms against D. Compare tail latency separately.

## Verification and reproduction

Use an isolated Windows Fish build and copy src/rust/posix before applying the test changes.

```cmd
set "NX_ABC_TAGS=F pF"
call llvm.cmd profile-abc
python -B tests\profile-libc\check-ea.py --lazy
python -B tests\profile-libc\abc-profile.py --lazy
python -B tests\profile-libc\abc.py --lazy
```

Prepare the F installation before running tests/profile-libc/lazy-exec.py.

A separate process held a writer handle while setting zero, setting one and removing the EA. Check completed updates and legacy fallback independently.
