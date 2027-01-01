# Performance acceptance criteria

This document defines the current acceptance scope for interactive latency,
heavy Git operations, stress checks and the installed `nxpool` upgrade test.
Run `./test.sh` from the checkout for the local unit and boundary suite.
Success is silent (exit 0). Failures produce a short summary (exit 1).
Use `--progress` for stage updates or `--report` for measurement summaries.
The runner allows 10 seconds per unit test, 30 seconds per other test and
10 minutes total. It continues after individual failures without retries.
Obtain approval before any detailed rerun. MINI installation, heavy Git and
multi-session stress tests run separately in the Windows release workflow.

## Lightweight interactive latency

The 50 ms target applies only to lightweight end-to-end interactive operations
for which a validated, comparable Linux baseline has a P90 at or below 50 ms.
Representative operations include entering and leaving a fixed Git working
directory with the real Fish and Oh My Fish prompt enabled, and running
ordinary `git status` in a fixed small repository. Keep OMF, shell profiles,
prompt probes and the requested command enabled throughout each measurement.

Use fixed, representative, version-controlled fixtures. Use the same operation,
tool versions, prompt configuration and repository fixture for Linux and MINI.
Record enough environment and load information to show that the comparison is
valid. At minimum record the OS and build identity, CPU and memory
configuration, CPU affinity, active test jobs, Git and shell versions, PATH
configuration, repository fixture identity and prompt setup. Run one isolated
test job on MINI at a time.

Run 10 warm-up rounds, then collect 99 measured rounds per operation.
Use a monotonic clock and preserve all 99 raw durations. Record the exact
command, exit status and output correctness for every repetition.
Use nearest-rank percentiles. P90 is the 90th sorted duration out of 99.
Report mean, median, low, high, P90, P95 and P99 in ms or MiB.

A workload is eligible for the 50 ms gate only when its comparable Linux P90
is at or below 50 ms and its environment has been validated. It passes when all
99 repetitions produce the expected result and its MINI P90 is at or below
50 ms. A validated Linux P90 above 50 ms means this workload has no 50 ms target.
Report both measurements without claiming a 50 ms pass. Report `NOT VALIDATED`
when the baseline or environment is unvalidated. Report `NOT RUN` when a
required run did not happen.

Do not cherry-pick samples, skip slow repetitions, change fixtures or
thresholds, remove OMF, or disable prompt probes to obtain a pass.

## Heavy operations and independent stress checks

Commands such as `git gc`, `git repack`, large checkouts and large-index work
have no 50 ms target. Run heavy work on disposable fixtures, one test job at a
time, outside lightweight latency measurements. Require successful completion,
correct output and repository integrity, with no OOM or process crash. Record
elapsed time as informational data only.

Large-index and ten-Fish-session checks are separate correctness and isolation
tests. Verify that Git data remains intact, the intended processes complete,
and one failed or terminated Fish session leaves the other sessions and pool
usable. These checks have no 50 ms target.

## Installed `nxpool` upgrade identity

Run this as a recurring package-upgrade regression, separately from performance
acceptance. Test a real package upgrade from the installed older version to the
new signed package. Verify that the running pool process resolves to the
installed `nxpool.exe` path and that the installed executable SHA-256 matches
the new package manifest. Start or restart the pool after upgrade before
checking its running process identity. A build-tree hash alone does not verify
the installed upgrade.

## Measurement inputs

Local tests exercise the acceptance rules with fixtures. They do not certify
a live MINI installation. Use `./test.sh --report --compare pair.json` to
evaluate a previously validated Linux and MINI measurement pair.
The JSON object contains `linux` and `mini` records. Each record includes

- `os` (Linux or MINI), `build`, `cpu`, `memory`, `affinity`, `load` and `jobs` (1).
- Matching `operation`, `git`, `shell`, `path`, `fixture`, `prompt` and `lightweight`.
- `validated` (true only after environment review) and `warmup` (10).
- Arrays `ms`, `exit` and `correct`, each with 99 entries in execution order.

Only lightweight `cd dirty`, `cd ..` and `git status` qualify. Other operations
and slower Linux baselines receive INFO. Supply reviewed environment metadata.
The controller checks the records for consistency but cannot verify their origin.
The Windows large-checkout prompt probe runs separately from Git maintenance.
It reports NOT VALIDATED without a comparable baseline.

Use `--memory private.json` with 99 post-warm-up private memory readings in MiB.
Five successive windows with strictly increasing medians flag a suspected leak.
There is no absolute memory cap. A plateau or isolated spike alone does not fail.
This trend check cannot prove that every allocation was released.
