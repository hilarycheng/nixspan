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
