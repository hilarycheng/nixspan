# Open problems

Add the report date and an unchecked box for each problem.
Remove the entire entry after you verify the fix.

- [ ] **2026-12-29 — Fish pauses while typing `git gc`**

  In Pytra, start Nixspan Fish with Oh My Fish and autosuggestions enabled.
  Enter the `rustTeam` repository and type `git gc` continuously without pressing Enter.
  Fish shows `git g`, pauses, then displays the final `c`.
  Running `set -g fish_autosuggestion_enabled 0` removes the delay in the reported session.

  The cause remains unknown. Compare the first attempt with repeated attempts.
  Measure input latency during Git completion, including the `$PATH/git-*` scan.
  Check whether the Fish reader waits for completion work.

  Verify that each character appears promptly with autosuggestions, Oh My Fish and the full Windows PATH enabled.
