# Performance acceptance criteria

This document defines the current acceptance scope for interactive latency,
heavy Git operations, stress checks and the installed `nxpool` upgrade test.
The criteria are documentation only until the executable changes below are
implemented.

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

For each operation, declare the warm-up count before running it. Collect 100
measured repetitions after warm-up. Use a monotonic clock and preserve all 100
raw durations. Record the exact command, exit status and output correctness for
every repetition. Report P90 using the nearest-rank method, where the selected
sample is rank 90 after sorting 100 durations. Use P90 for acceptance, not P95.

A workload is eligible for the 50 ms gate only when its comparable Linux P90
is at or below 50 ms and its environment has been validated. It passes when all
100 repetitions produce the expected result and its MINI P90 is at or below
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

## Executable changes still required

The current implementation does not enforce this protocol.
`tools/packages/rules.py` currently checks every sample against 50 ms, rather
than checking a 100-sample P90. `tests/lifecycle/release_gate.py` currently
starts `git gc` during the non-switching prompt measurement and mixes prompt
timing with that system load. The executable acceptance must be updated before
any run can claim compliance with this document.

The implementation work requires a Linux baseline and MINI environment
validator, raw-sample capture with command results, P90 calculation, and
separate scheduling for lightweight, heavy and stress suites. Add the
installed-running `nxpool` identity check to the recurring package-upgrade
test. Until those changes land and are exercised, report the affected gates as
`NOT VALIDATED` or `NOT RUN`.
