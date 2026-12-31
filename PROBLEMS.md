# Open problems

Add the report date and an unchecked box for each problem.
Remove the entire entry after you verify the fix.

- [ ] **2026-12-30 - Git runs out of memory after base or package updates**

  The user reports that this problem returns after each new base or package update.
  In Pytra, start `fish-pool.exe` with Oh My Fish and enter a large Git repository.
  The prompt can print `fatal: Out of memory, malloc failed (tried to allocate 366727 bytes)`.

  The installed `nixspan-runtime 1-11` still contained the old `nxpool.exe`.
  Commit `008d62a` removed the default 32 MiB worker and 256 MiB pool limits.
  Git for Windows failed under a 32 MiB limit on a synthetic 360,000-entry index.
  The exact Nixspan failure remains unverified.

  Check how each release builds, versions, packages and installs the runtime.
  Prevent base rebuilds and package upgrades from restoring an older pool binary.
  Compare the installed binary hash with the fresh build after each upgrade.
  Test a clean base install and repeated package upgrades without a standalone patch.
  Restart Pytra and verify the prompt and Git commands on a disposable large repository.
  Add this regression test to release checks before closing the issue.
