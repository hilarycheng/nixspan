# Performance acceptance criteria

## Run acceptance

Run `./test.sh` on the Linux release controller from a clean, committed checkout.
This runs local tests, upstream and release checks, Linux timing and a fresh MINI build.
It uses the configured signing key on MINI and previous release for the Windows installation tests.
It does not publish the candidate or change `dist/latest`.
Only `python3 -B tools/release.py build` promotes a verified release.

| Option | Scope |
| --- | --- |
| Default | Full acceptance. Success produces no output and returns 0. |
| `--progress` | Show major stages, package results, DONE, ERROR and FINISH. |
| `--report` | Show completed stages and the report path. Statistics stay in the report. |
| `--timeout SECONDS` | Set the overall deadline, including local tests, compilation and cleanup. |
| `--local` | Run the controller suite only. This cannot certify a MINI installation. |
| `--baseline FILE` | Use reviewed Linux measurements instead of running the Linux probe. |

Local tests allow 10 seconds per unit case and 30 seconds per other case, up to ten minutes total.
The full run defaults to six hours including compilation. The Windows build allows up to five hours.
The final installation and stress suite allows up to two hours, subject to the remaining overall budget.
The controller reserves 135 seconds for remote cleanup. Individual runtime scripts normally allow ten minutes.
Maven allows thirty minutes. These deadlines protect the runner from hangs.

## Python scope

The release excludes the Native Python interpreter, python-installer and Byobu.
The runner omits their package, runtime, performance and boundary checks.
This also excludes the Python-based console control fixture.
Host Python runs the controller, build tools and test drivers. The upstream source policy still applies.

## MINI build output

The default run stays silent on success. Use `--progress` for package results such as `AWK SUCCESS`.

### MINI cache preflight

Before Windows compilation, MINI verifies each [locked input](../tools/packages/cache-inputs.txt) by relative path and SHA-256.
The default cache is `~/src/nxutils26/build`. Set `NIXSPAN_INPUTS` to use another cache root.
Only listed downloads enter the workspace. Missing, redirected or modified inputs stop the build.
The short report includes the failure count and examples. Individual recipes still verify their own upstream checksums.

- Keep htop and PDCurses under `upstream/`, alongside the MSYS2 Fish and PCRE2 benchmark packages.
- Keep MinGit, OMF and the default theme under `interop/`. The benchmark uses offline staging.
- Lock individual Cargo crates, Go proxy files and Neovim dependencies under `win-tools-src/`.
- Update the manifest with every direct or indirect dependency change. Verify new files against the upstream recipe or lockfile.

The preinstalled LLVM toolchain, JDK and Maven launchers have separate presence checks.
The Linux Fish builder independently verifies its pinned Rust and LLVM inputs with `inputs.sha256`.
The standalone LLVM bootstrap uses the MSYS2 package database. Acceptance uses the installed toolchain.

### Host Python and installation checks

MINI checks the SHA-256 of the Windows CPython 3.12 wheels under `ssh-host/`.
Preflight extracts them into the disposable `build/ssh-site` and imports Paramiko before compilation.
These dependencies support the loopback OpenSSH peer. They stay outside the release packages.

Split validation checks the pool, Fish, Bash, pacman and stty in Base with coreutils.
The release inventory must still contain Zsh and Git. Full installation checks require their installed binaries and hashes.
Both modes check all installed images and package ownership records.

### Build diagnostics

Silent tests redirect output to write-only handles and open a separate reader on failure.
The utility fixtures capture Fish startup errors and wait up to 15 seconds for readiness.
Runtime reports keep the child traceback and reason together. The controller suppresses duplicate runtime summaries.
Git HTTPS acceptance requires network access to GitHub.
Installed Git runs one shallow clone of [octocat/Hello-World](https://github.com/octocat/Hello-World) through Fish.
It uses the packaged CA bundle and checks the README in a disposable checkout.
The clone times out after 90 seconds. Success is silent. Failures include a short diagnostic.
Zsh disables BG_NICE for background jobs. Script checks still require clean stderr.
The profiling fixture keeps the original home and temporary directories.
The runner copies installed programs and themes after the offline installation completes.
Version mismatches identify the affected metadata fields. They cannot establish a 50 ms result.

The SDK reports runtime, Fish ABI and utilities separately. Utility failures identify the active dependency.
MINI captures each recipe locally and discards successful logs without reading them.
A failed recipe stops the build. MINI sends the package name, exit code and a short diagnostic.
MINI reads the failed stage after Bash exits, before workspace cleanup.
The controller saves concise failures in `build/acceptance-errors.txt` and removes that report after a successful full run.
Diagnostics include the command or entry point and relevant Python traceback locations. Compiler command lines stay on MINI.
Nixspan applies strict warning checks to its own code. Upstream warnings do not trigger project lint failures.
An actual dependency failure still blocks the build. The runner never retries a failed package.

## Benchmark coverage

Full acceptance runs the serial [benchmark driver](../tests/performance.py).
Linux benchmarks require GCC, Git and Fish. They have 15 minutes. The Windows benchmark stage has 90 minutes after installation checks.
Each command has a separate timeout. All stages share the overall deadline.
The runner never retries a failure. Request approval before a detailed rerun.

| Stage | Measurements |
| --- | --- |
| Linux and MSYS2 | Process creation, allocation, file access, process execution, descriptors and libc |
| Linux Git and Fish | Trace2 stages, direct process creation and Fish command timings on disposable repositories |
| Windows | MSVC and Clang comparisons, I/O, launch phases, suspended starts, memory writes, handles, scheduling and functions |
| Installed shells | Fish, Git metadata, prompt rendering, command timing, paths and image lease release |
| Lifecycle | Process creation, worker pools, warm execution and precreation |
| Instrumentation | libc variants, access checks, lookup traces and prompt phases |

Each timing series excludes 10 warm-ups and includes 99 measured rounds.
Rotating comparisons repeat complete series for each variant.
Save mean, median, low, high, P90, P95 and P99 for each series.
The controller writes `build/acceptance-summary.json`. The summary includes Linux benchmark statistics.
Sample output stays private. The default command returns 0 silently on success.
Only validated interactive operations qualify for the 50 ms P90 limit.
Memory usage fails acceptance only for leaks. Memory write timings are diagnostic.

Native Fish uses the installed launcher and the private prompt profiler.
Windows lifecycle tests verify the Native Fish executable and its paired module before measurement.
The legacy Git stage decoder requires an external instrumented profile and daemon log.
It is an offline analysis tool outside the automatic suite.

Independent cases continue after failures. A failed prerequisite blocks dependent work.
Errors return 1 with up to eight short messages. The runner never retries a failed test.
Get approval before any detailed rerun.

The Windows workflow checks relocated runtime packages, split packages, SDK sessions and installed images.
Only the clean installation runs client tests, shell isolation, Git stress, Maven, performance and memory checks.
Upgrade checks compare installed package versions, file ownership and SHA-256 hashes with the clean installation.
The upgrade must preserve user data. It produces no performance samples.
A failed runtime check prevents promotion even if the later installation tests pass.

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
Use a monotonic clock and keep all 99 raw durations until validation finishes. Record the exact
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

## Live measurements and reports

The [Linux probe](../tests/linux_prompt.py) stages the repository profile from `tools/packages/base/nixspan.fish` in a temporary home.
It uses the packaged Fish settings and OMF overrides without changing the host configuration.
It downloads missing OMF and default theme archives into `build/interop` and verifies their pinned SHA-256 hashes.
Run it on a matching Linux installation to prepare a baseline for another controller.

```sh
mkdir -p build
python3 -B tests/linux_prompt.py --output build/linux.json
./test.sh --baseline build/linux.json --progress
```

Keep the baseline outside the checkout or in ignored `build/` storage.
The release build also accepts a file through `NIXSPAN_LINUX_BASELINE`.
The baseline maps each operation to its Linux record.
The controller compares each operation against both Windows installations.
It checks Git and Fish versions, profile and prompt hashes, PATH and fixture identity.
Missing or incomparable baselines block acceptance. Independent MINI checks still run.

Both probes create a three-file repository on branch `demo` and modify `file-1`.
They run `cd dirty`, `git status` and `cd ..` with the real prompt.
Each operation must return zero and restore the expected prompt.
The status output must include the branch and modified file.

## Output and retention

| Command | Saved measurements |
| --- | --- |
| Full acceptance | `build/acceptance-summary.json` |
| Standalone benchmarks | `build/performance.jsonl` |
| Local `--compare` or `--memory` | `build/offline-summary.json` |
| Linux probe with `--output FILE` | Explicit baseline for later review |

Standalone test scripts return 0 silently on success.
The runner captures internal events, shell protocols and native timings without displaying sample output.
On failure, read the script name, exit code, relevant traceback locations and short reason.
The runner shows up to eight failures. It never requests a detailed rerun automatically.

The controller validates raw samples in memory or temporary storage.
Shared CSV files remain available until all dependent checks finish.
Successful runs discard temporary logs, profiles and raw measurements.
The summary includes heavy Git timings. Standalone measurements append one JSON record per series.
Existing reports, input baselines and explicitly exported files remain outside temporary storage.
The Linux probe requires a new path for each explicit baseline export.

## Offline measurement inputs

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
The large-checkout prompt probe runs separately from Git maintenance. Its timings are informational.

The `--compare` and `--memory` options select local analysis only.
Use `--memory private.json` with 99 post-warm-up private memory readings in MiB.
Five successive windows with strictly increasing medians flag a suspected leak.
There is no absolute memory cap. A plateau or isolated spike alone does not fail.
This trend check cannot prove that every allocation was released.
