# K variant access checks for missing paths

K extends the isolated J libc. For R_OK or F_OK alone, NtQueryInformationByName checks resolved paths for missing files. Results never persist across calls. Explicit .exe names, directory requests, W_OK, X_OK and combined modes retain J behavior. Devices and installed commands take precedence. [lookup-prompt.md](lookup-prompt.md)

STATUS_OBJECT_NAME_NOT_FOUND maps to ENOENT. STATUS_OBJECT_PATH_NOT_FOUND still triggers parent link resolution within the existing depth limit.

## MINI Windows VM

MINI ran Fish 4.9.3, default OMF and Git 2.56.1 on a clean nxbranch. The timing covers both prompts after ls. [access-times.csv](access-times.csv)

| variant | P50 ms | P95 ms |
| --- | ---: | ---: |
| J | 47.53 | 70.43 |
| K | 46.16 | 66.31 |

K had a lower P50 in all eight rounds. The unrounded difference was 1.37 ms.

## File queries per prompt

Separate traces covered five Git commands and date over 30 runs each. [access-J.csv](access-J.csv) [access-K.csv](access-K.csv)

| calls | J | K |
| --- | ---: | ---: |
| NtCreateFile | 126 | 86 |
| NtOpenFile | 11 | 11 |
| NtQueryInformationByName | 238 | 287 |
| total | 375 | 384 |
| successful opens | 77 | 77 |
| failed opens | 60 | 20 |

Compare command, caller, path, access mode, options and NTSTATUS. Successful opens remain unchanged.

## Executables and ordinary files

The Native access-check benchmark timed batches of 16 queries in one process.

The first variant also queried metadata for .exe paths. Direct R_OK and F_OK hits slowed by 9.51% and 10.72%, respectively. [access-first.csv](access-first.csv) [access-exe.csv](access-exe.csv)

| 16 queries per batch | J | K |
| --- | ---: | ---: |
| .exe hit R_OK | 126.66 | 126.48 |
| .exe hit F_OK | 114.85 | 113.19 |
| .exe hit X_OK | 134.51 | 134.37 |
| implicit .exe hit X_OK | 251.80 | 250.83 |
| implicit .exe hit stat | 279.71 | 277.98 |
| regular filemissing R_OK | 36.42 | 5.27 |
| regular filemissing F_OK | 33.82 | 5.70 |
| regular filehit R_OK | 126.04 | 136.95 |
| regular filehit F_OK | 114.82 | 126.24 |

Executable hits showed no consistent change. Missing ordinary files became cheaper. Existing ordinary files incurred an extra query.

## Verification and reproduction

J and K each completed 128 Native permission rounds. Tests used temporary ACLs, sharing conflicts, links and resource checks.

Run these commands in the J Windows environment. Build the trace variants before collecting results.

```cmd
set "NX_ABC_TAGS=J K tJ tK"
set "NX_PROBE_EXE="
call llvm.cmd profile-abc
python -B tests\profile-libc\access.py
python -B tests\profile-libc\check-ea.py --access --paths
python -B tests\profile-libc\paths.py J
python -B tests\profile-libc\paths.py K
python -B tests\profile-libc\abc.py --access
python -B tests\profile-libc\access-report.py
```

Set NX_PROBE_EXE=1 before building the first variant. Its benchmark covered only the initial cases.
