# Nixspan package roadmap

The first milestone is a working pacman installation that can install, upgrade
and remove one Nixspan utility in an isolated prefix. Use the same package
workflow for Git, OpenSSH, tmux, CPython, Byobu, Oh My Fish (OMF), terminal
editors and Zsh.

Unchecked items describe planned work. The current Git port supports selected
prompt queries. Fish and Bash already support Windows drive paths through the SDK.

## 1. Bootstrap pacman and the package repository

- [ ] Build upstream pacman and libalpm from pinned sources. Start with an
      inventory of build tools, libraries and missing SDK calls. Include archive
      handling, HTTPS downloads and package signature verification.
- [ ] Use the existing host build tools to produce the first pacman package and
      its dependencies. Provide a repeatable bootstrap for an empty prefix
      without requiring an installed Nixspan pacman.
- [ ] Define a Nixspan repository and architecture identifier. Track SDK ABI
      requirements, runtime dependencies, versions, licenses and source hashes.
      Keep incompatible MSYS2, Linux and Windows packages out of this repository.
- [ ] Add package recipes and a reproducible workflow using makepkg and repo-add.
      Generate signed packages and repository databases. Test rejection of
      untrusted signatures, altered archives and incomplete downloads.
- [ ] Package each utility stub and its matching `.nx.dll` together. Verify the
      pair before activation. Track ownership of shared libraries and data files.
- [ ] Keep pacman configuration, keys, package database and cache inside the
      installation prefix. Preserve user configuration and custom `fstab` entries.
- [ ] Test a local repository with `pacman -S`, `-Q`, `-Qo`, `-Syu` and `-R`.
      Cover dependencies, conflicts, concurrent transactions, interrupted
      upgrades and files locked by active workers. Verify recovery leaves a
      usable installation with matching binaries and database records.

## 2. Extend the SDK as packages require it

- [ ] Keep upstream changes limited to build integration. Implement shared
      platform behavior in the SDK. Record blockers before proposing exceptions.
- [ ] Test drive paths, custom mounts, relative paths, rename, locking and
      permissions. Preserve Windows ACL enforcement.
- [ ] Cover process creation, descriptor inheritance, pipes, signals, exit codes
      and the working directory inherited after `cd` in Fish and Bash.
- [ ] Provide sockets, DNS, local IPC, terminal modes, PTY support through
      ConPTY, resize notifications and independent service lifetimes.
- [ ] Package shared dependencies as needed, including zlib, OpenSSL, libcurl,
      libarchive, ncurses and libevent. Verify TLS certificate validation.
- [ ] Preserve the worker pool for short commands. Test isolation of process
      state and handles. Keep persistent services independent of shell cleanup.

## 3. Full upstream Git

- [ ] Expand the existing Git port into one complete Git installation. Preserve
      fast prompt queries and measure Fish prompt latency before and after.
- [ ] Test init, add, commit, status, diff, checkout, merge and rebase in
      disposable repositories. Include helpers, hooks, locking and configuration.
- [ ] Test clone, fetch, pull and push against controlled HTTPS and SSH remotes.
      Use Nixspan Git and SSH without falling back to host executables.

## 4. OpenSSH Portable

- [ ] Package ssh, scp, sftp, ssh-keygen, ssh-agent and ssh-add. Defer sshd.
- [ ] Verify interactive sessions, terminal resize, host key checks, file
      transfers and Git over SSH using temporary test keys.
- [ ] Retain upstream key protections and Windows ACLs. Defer additional
      Nixspan-specific private key ACL checks.
- [ ] Run ssh-agent independently of Fish. Test agent discovery, key loading,
      explicit shutdown and cleanup. Avoid blocking unrelated workers.

## 5. tmux

- [ ] Port upstream tmux with libevent, ncurses and terminfo. Use tmux as
      the initial Byobu backend. Defer GNU Screen.
- [ ] Test panes, windows, keyboard input, Unicode, colors and resizing with
      Fish and Bash. Detach, close the launching shell and reattach from a new
      terminal. Verify the server exits when its final session ends.

## 6. CPython

- [ ] Build upstream CPython against the Nixspan SDK. Evaluate a
      `python.exe` and `python.nx.dll` pair with fresh interpreter state per run.
- [ ] Test imports, shebangs, pathlib, os, subprocess, pipes, signals, sockets,
      TLS, virtual environments and pip. Check `/home`, `/tmp` and `/c/Projects`.
- [ ] Identify unsupported POSIX operations, including fork. Define extension
      ABI and wheel compatibility before distributing native extensions.
      Test a pure Python package and an extension built for Nixspan.

## 7. Byobu

- [ ] Package upstream shell scripts, status helpers, key bindings and tmux
      configuration. Test launch, split, navigation, detach and reattach.
- [ ] Run the F9 configuration interface using Nixspan Python. Package its
      required modules and verify settings persist across sessions.

## 8. Oh My Fish

- [ ] Package OMF and the bundled default and bobthefish themes. Preserve
      `/usr/share/omf/repositories` as a repository list file.
- [ ] Verify theme discovery, index refresh, installation, switching, updates
      and removal with Nixspan Git. Keep user-installed themes separate from
      files owned by pacman. Verify offline startup with an installed theme.

## 9. Terminal editors

- [ ] Package GNU nano first. Verify UTF-8 editing, search, save and terminal
      restoration after exit.
- [ ] Package Vim with its runtime files. Test syntax highlighting, undo,
      swap recovery and use as a Git commit editor.
- [ ] Package Neovim with its runtime and dependencies. Test Lua configuration,
      embedded terminals, external jobs and headless execution.
- [ ] Run each editor directly and inside tmux. Check resizing, keyboard input,
      paths containing spaces and editing files on mapped Windows drives.

## 10. Zsh

- [ ] Package upstream Zsh, its modules and completion functions. Keep the
      existing default shell unchanged.
- [ ] Verify startup files, history, completion, pipelines, job control and
      PATH lookup. Test interactive use inside tmux and Byobu.

## 11. Image optimization and compression utilities

- [ ] Package pngcrush. Test lossless PNG optimization with transparency,
      palette images and metadata. Compare decoded pixels before and after.
- [ ] Identify the intended jpegcrush upstream project and license before
      packaging it. Verify its CLI and whether it performs lossy or lossless
      compression. Do not silently substitute a different JPEG utility.
- [ ] Package XZ Utils. Audit the existing xz console port and add missing
      commands including unxz, xzcat and xzdec. Avoid conflicting xz owners.
- [ ] Package the Brotli CLI and shared library. Test compression and
      decompression from files and standard streams.
- [ ] Package Zstandard (zstd, unzstd, zstdcat and libzstd). Build it during
      pacman bootstrap if required for package archives.
- [ ] Test XZ, Brotli and Zstandard with byte-for-byte round trips, pipelines
      in Fish and Bash, truncated input and paths containing spaces.

## Additional package candidates

These are suggestions for prioritization. Check for an existing port before
adding a recipe.

| Priority | Packages | Use |
| --- | --- | --- |
| High | gawk, jq | Process text, logs and JSON in scripts |
| High | GNU Make, pkgconf | Build packages and locate dependencies |
| High | rsync | Synchronize directories locally and over SSH |
| Medium | fzf, fd | Search files and select commands interactively |
| Medium | bash-completion, man-db, groff | Complete commands and read local manuals |
| Medium | bc, dos2unix | Perform calculations and convert line endings |
| Medium | bzip2, 7-Zip | Handle additional archive formats |

Move any required build dependency into the milestone that first needs it.

## Release checks for each milestone

- [ ] Build from pinned upstream sources and run package-specific checks in
      an isolated prefix. Exercise both Fish and Bash without host tools on PATH.
- [ ] Check startup latency, worker cleanup, persistent services and upgrades
      from the previous package. Recheck Java and Maven after SDK changes.
- [ ] After tests pass, install into `nixspan_bin` and repeat smoke tests.
      Commit the recipes, SDK changes and tests with an English Conventional
      Commit message. Push and verify the remote revision.
