# Git prompt process lifecycle in H

MINI used Fish 4.9.3, default OMF, Git 2.56.1 and clean nxbranch with 32 files. H reads $LXMOD through FileStatLxInformation. Only the test build adds probes. Pipe markers time both prompts after ls -la, excluding shell and daemon startup. Alternate the first build over four rounds with five warmups and 30 samples each. [lx-prompt.md](lx-prompt.md)

| variant | P50 ms | P95 ms |
| --- | ---: | ---: |
| H | 50.46 | 53.97 |
| H with probes | 52.72 | 56.97 |

The previous H result was 50.51 ms. The current builds differed by 2.26 ms at P50. Build and measurement variance prevent extrapolating individual phases to earlier totals. [h-wall.csv](h-wall.csv) [h-samples.csv](h-samples.csv) [h-phases.csv](h-phases.csv)

## Per-command P50 in milliseconds

| command | spawn to status collection | claim | load | main | terminate | ns_wait overlap | reap |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| git symbolic-ref | 6.84 | 0.84 | 0.51 | 3.17 | 0.95 | 3.46 | 0.12 |
| git rev-parse | 5.79 | 1.00 | 0.51 | 1.95 | 1.09 | 2.64 | 0.13 |
| git diff-index | 9.95 | 0.86 | 0.50 | 6.20 | 1.00 | 6.05 | 0.39 |
| git diff | 6.37 | 1.05 | 0.50 | 2.63 | 1.00 | 3.72 | 0.07 |
| git rev-list | 11.87 | 0.95 | 0.51 | 7.97 | 1.02 | 8.41 | 0.42 |
| date | 3.85 | 1.06 | 0.46 | 0.09 | 0.77 | 1.26 | 0.36 |
| five Git commands and date | 44.91 | 5.94 | 3.17 | 22.07 | 5.97 | 23.85 | 1.46 |

Sum six commands per sample before taking column medians. Individual medians do not add up. The raw data contains 840 rows including ls. Wall-time rows match sample positions from separate runs.

## Investigation priorities

Examine repeated opens in git rev-list and git diff-index first. [h-nt.csv](h-nt.csv)

Claim time of 5.94 ms includes 0.65 ms for pipe connection. Separate request handling from worker and scheduler delays.

## Verification and reproduction

Use the isolated H and pH installations. Copy src/rust/posix into the build workspace before rebuilding.

```cmd
set "NX_FLOW_H=1"
call llvm.cmd profile-prompt
python -B tests\profile-prompt\h.py
python -B tests\profile-prompt\h-idle.py
set "NX_ABC_TAGS=pH"
call llvm.cmd profile-abc
python -B tests\profile-prompt\h-nt.py
```

build/flow-h uses a private mailbox and module entry points. Keep all instrumented components together.
