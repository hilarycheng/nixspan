# Open problems

Add the report date and an unchecked box for each problem.
Remove the entire entry after you verify the fix.

- [ ] 2026-12-30: Maven 3.9.8 cannot launch Java when `JAVA_HOME` is a native Windows drive-letter path containing spaces.
  - Reported while running the POSIX `mvn` script under NixSpan, with a JDK 21 installation at `C:\Program Files\Java\jdk-21`.
  - Observed error (working directory anonymized):
    ```text
    /c/Projects/apache-maven-3.9.8/bin/mvn: line 195: /c/Projects/<project-dir>/C:\Program Files\Java\jdk-21/bin/java: Invalid argument
    ```
  - Suspected issue: the path passed to the process launcher is treated as relative to the POSIX working directory rather than as an absolute Windows path. Investigate drive-letter path recognition, quoting, environment-variable conversion, and execution of native Windows binaries; do not assume Maven itself is at fault.
  - Acceptance: reproduce with a generic test project and a Windows `JAVA_HOME` containing spaces; `mvn -v` and a normal Maven build must launch the correct JDK from an unrelated POSIX working directory without a prefixed working directory or manual path conversion. Verify already-POSIX `JAVA_HOME` paths also still work.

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
