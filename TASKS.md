# Nixspan package roadmap

The first milestone is a working pacman installation that can install, upgrade
and remove one Nixspan utility in an isolated prefix. Use the same package
workflow for Git, OpenSSH, tmux, Oh My Fish (OMF), terminal
editors and Zsh.

Checked items record completed work. Unchecked items include remaining work
and known limitations. The [offline package bundle](docs/offline-packages.md)
installs Git and OpenSSH through pacman. The existing developer installation
remains separate.

## Current release scope

Focus on SDK and libc correctness, worker cleanup and portable packaging.
Keep Windows ACLs, process limits and upstream sources unchanged.
Require Git and OpenSSH in both the pacman installation and the Full ZIP.
Verify host key rejection, public key login, SCP and SFTP in Fish and Bash.
Run Git clone, fetch, pull and push over SSH using the packaged client.
Use the [performance acceptance criteria](docs/performance-acceptance.md) for
future latency and upgrade-identity results. The current executable gates need
updates before they can report acceptance against those criteria.

## 1. Bootstrap pacman and the package repository

- [x] Build upstream pacman 7.1.0 and libalpm 16 on the SDK. Verify the
      signed local database and archives using the embedded public key.
- [x] Export separate base and offline repository ZIPs. Release 093 tests
      catalogue sync, selective installation, removal, reinstallation and dependency protection.
      Release 094 extracts directly into a chosen folder and preinstalls GNU coreutils for both shells.
      Release 095 ships the signed catalogue in the base. The first Fish command can be `pacman -Sl`.
- [ ] Evaluate signed repository updates over HTTPS. The portable base
      currently accepts only its local repository.
- [x] Use the existing host build tools to produce the first pacman package and
      its dependencies. Provide a repeatable bootstrap for an empty prefix
      without requiring an installed Nixspan pacman.
- [ ] Define a Nixspan repository and architecture identifier. Track SDK ABI
      requirements, runtime dependencies, versions, licenses and source hashes.
      Keep incompatible MSYS2, Linux and Windows packages out of this repository.
- [ ] Add package recipes and a reproducible workflow using makepkg and repo-add.
      Generate signed packages and repository databases. Test rejection of
      untrusted signatures, altered archives and incomplete downloads.
- [x] Package each utility stub and its matching `.nx.dll` together. Verify the
      pair before activation. Track ownership of shared libraries and data files.
- [x] Keep pacman configuration, public key, database and cache in the installation prefix.
      Verify user settings and custom `fstab` entries after a signed repository update.
      Release 091 tests both shells against 090 Full. Private keys stay on the builder.
- [ ] Test a local repository with `pacman -S`, `-Q`, `-Qo`, `-Syu` and `-R`.
      Cover dependencies, conflicts, concurrent transactions, interrupted
      upgrades and files locked by active workers. Verify recovery leaves a
      usable installation with matching binaries and database records.
      Release 091 covers conflicts, active readers, competing transactions and cancellation before commit.
      Abrupt termination during extraction still needs recovery testing.

## 2. Extend the SDK as packages require it

- [x] Build Git and OpenSSH without changing upstream application logic.
      Implement shared platform behavior in the Nixspan SDK.
- [ ] Keep upstream changes limited to build integration. Implement shared
      platform behavior in the SDK. Record blockers before proposing exceptions.
- [x] Test drive paths, custom mounts, relative paths, rename, locking and
      permissions. Preserve Windows ACL enforcement.
      Release 096 tests anchored lookups, partial record locks and Windows sharing denials.
      See [file access and locking limits](docs/sdk-file-io.md).
- [x] Cover process creation, descriptor inheritance, pipes, signals, exit codes
      and the working directory inherited after `cd` in Fish and Bash.
      Release 096 adds [SDK and shell checks](tests/README.md#posix-sdk-and-packaged-shells)
      for signal status, close-on-exec, closed pipes, user identity and resource cleanup.
- [x] Add DNS resolution, outbound IPv4 and IPv6 TCP connections, socket
      pairs and local streams within an authenticated worker pool.
- [x] Support raw console input and window changes for interactive SSH under
      ConPTY. Verify that an agent started separately survives Fish exit.
- [ ] Extend networking and service support beyond these cases. Local socket
      names are scoped to the pool. Inbound TCP listeners and general service
      lifecycle management remain unverified.
- [x] Build zlib, OpenSSL 3.6.3 and libcurl for Git. Verify TLS hostname and
      certificate checks, including rejection of an untrusted certificate.
- [ ] Package shared dependencies through pacman, including zlib, OpenSSL,
      libcurl, libarchive, ncurses and libevent.
- [x] Preserve the worker pool for short commands. Test isolation of process
      state and handles. Keep persistent services independent of shell cleanup.
      Release 092 checks concurrent shell isolation, active image locks, handle counts and detached tmux sessions.

## 3. Full upstream Git

- [x] Install Git 2.56.1 with upstream builtins and transport helpers. Remove
      the legacy `nxgit` daemon and route Fish and Bash to `/bin/git`.
- [x] Match all 33 prompt query cases. In a warm Fish session, median time
      for `symbolic-ref --quiet --short HEAD` and `rev-parse --git-dir` together
      fell from 56.2 ms to 40.6 ms on an empty repository.
- [x] Measure both prompt functions with default and bobthefish themes.
      [Release 087 timings](docs/execution-performance.md) include nested Git
      commands on clean repositories with 32, 1,000 and 10,000 tracked files.
      Fish startup and terminal painting are outside this measurement.
- [x] Test init, add, commit, status, diff, checkout, merge and rebase in
      disposable repositories under Fish and Bash. Cover helpers, hooks,
      locking and configuration.
- [x] Test clone, fetch, pull and push against controlled loopback HTTPS and
      SSH remotes using native Nixspan clients without host fallback.
- [ ] Support interactive HTTPS credential prompts in the CLI.

Perl and Tcl/Tk tools, including Git GUI, are outside the distribution scope.
Python-based optional helpers are on hold. Build-only tools stay on the Windows builder.

## 4. OpenSSH Portable

- [x] Install OpenSSH Portable 10.6p2 clients `ssh`, `scp`, `sftp`, `ssh-keygen`,
      `ssh-agent` and `ssh-add`. The server (`sshd`) is out of scope.
- [x] Verify interactive input, terminal resize, clean exit, host key rejection,
      public key login, SFTP and SCP transfers and Git over SSH with temporary
      keys on loopback.
- [x] Retain upstream key protections and Windows ACL enforcement. Additional
      Nixspan-specific private key ACL checks remain deferred.
- [x] Run a foreground agent in a separate Bash process with
      `ssh-agent -D -a /tmp/nixspan-agent`. Set `SSH_AUTH_SOCK` to the same path
      in Fish. Verify key loading, listing, removal and disconnection after
      terminating the launcher across independent Fish sessions.
- [x] Link the SDK zlib into OpenSSH. Verify uncompressed defaults and
      delayed compression in both directions for SSH, SCP, SFTP and rsync.
      Keep strict host key checking in the loopback tests.
- [ ] Enable DNS SSHFP verification. The SDK lacks DNS resource record lookup for SSHFP.

Further ssh-agent work, including automatic startup and `ssh-agent -k`, is outside the current scope.
Keep the existing client tools available.

## 5. tmux

- [x] Package upstream tmux 3.8a with libevent and wide ncurses.
      Use the built-in terminal descriptions for the console.
- [x] Test panes, windows, keyboard input, Unicode, colors and resizing with
      Fish and Bash. Detach, close the launching shell and reattach from a new
      terminal. Verify the server exits when its final session ends.

## 6. CPython (historical)

- [x] Build CPython 3.14.11 against the Nixspan SDK. Ship matched python
      and python3 pairs with separate interpreter state for each invocation.
- [x] Test imports, shebangs, pathlib, subprocess, binary pipes, child SIGKILL,
      socket pairs, verified loopback TLS and isolated virtual environments.
      Exercise `/home` and `/tmp` from Fish and Bash.
- [x] Create isolated virtual environments on a mounted project and run
      their Python subprocesses. Test UTF-8 names and spaces in both shells.
- [x] Package PyPA installer for local pure Python libraries. Verify wheel
      records, environment isolation, collisions and concurrent installation.

Further Python changes are on hold, including pip memory use and extension support.
The current release excludes CPython, `nxwheel` and Byobu from packaging and acceptance.

## 7. Byobu (historical)

- [x] Package upstream shell scripts, status helpers, key bindings and tmux
      configuration. Test launch, split, navigation, detach and reattach.
- [x] Run the F9 configuration interface using Nixspan Python. Package its
      required modules and verify settings persist across sessions.

## 8. Oh My Fish

- [x] Package OMF and the bundled default and bobthefish themes. Preserve
      `/usr/share/omf/repositories` as a repository list file.
- [x] Verify theme discovery, index refresh, installation, switching, updates
      and removal with Nixspan Git. Keep user-installed themes separate from
      files owned by pacman. Verify offline startup with an installed theme.

## 9. Terminal editors

- [x] Package GNU nano first. Verify UTF-8 editing, search, save and terminal
      restoration after exit.
- [x] Package Vim with its console runtime. Verify syntax highlighting, undo and UTF-8 saves.
- [x] Build Vim 9.1.1230 as the native `vi` package. Recover preserved swaps
      with both Vim builds. Save and cancel Git commits interactively with
      `-c core.editor=vi` under Fish and Bash. Check the commit count and locks.
- [x] Package Neovim with its runtime and dependencies. Test Lua configuration,
      embedded terminals, external jobs and headless execution.
- [x] Run vi, nano, Vim and Neovim directly and inside tmux. Check resizing,
      keyboard input and UTF-8 saves on a custom NTFS mount with spaces.
- [x] Resolve custom absolute mount paths in Windows Vim and Neovim operands.
      Test nested mounts, command literals and option termination in both shells.

## 10. Zsh

- [x] Package upstream Zsh, its modules and completion functions. Keep the
      existing default shell unchanged.
- [x] Verify startup files, concurrent history, completion, pipelines, job control
      and PATH lookup in both Fish and Bash.
- [x] Start Zsh interactively in a tmux pane and return to the calling shell.
- [x] Test interactive use inside Byobu.

## 11. Image optimization and compression utilities

- [x] Package pngcrush. Test lossless PNG optimization with transparency,
      palette images and metadata. Compare decoded pixels before and after.
- [x] Package XZ Utils. Audit the existing xz console port and add missing
      commands including unxz, xzcat and xzdec. Avoid conflicting xz owners.
- [x] Package the Brotli CLI and shared library. Test compression and
      decompression from files and standard streams.
- [x] Package Zstandard (zstd, unzstd, zstdcat and libzstd). Build it during
      pacman bootstrap if required for package archives.
- [x] Test XZ, Brotli and Zstandard with byte-for-byte round trips, pipelines
      in Fish and Bash, truncated input and paths containing spaces.

JPEG tools are on hold, including jpegtrans and the previously proposed jpegcrush.

## Additional packages

- [x] Package bash-completion. Verify real Tab completion for Make targets,
      command options and files in an interactive Bash session.
- [x] Package rsync. Test local copies, deletion, checksum updates, SSH
      transfers, host key rejection and Ctrl+C in Fish and Bash.
- [x] Ship fd and fzf. Test searches, hidden files, filters and pipelines.
- [x] Package dos2unix and unix2dos. Check file and pipe conversions.
- [x] Package 7-Zip. Test archives, binary output and rejection of truncated input.
- [x] Ship GNU bc and dc. Check arbitrary precision, the math library, scripts and pipelines.
- [x] Provide awk and gawk from one GNU Awk build. Exercise CSV input,
      UTF-8 text, arrays, regular expressions and upstream regression cases.
- [x] Package GNU Make. Check incremental builds, parallel recipes,
      recursive invocations, failure handling and foreground cancellation.
- [x] Ship jq, pkgconf, pkg-config and the bzip2 command suite.
      Run the upstream jq tests in both Fish and Bash.
- [x] Ship curl, wget, ripgrep, telnet and nc. Verify client transfers on
      loopback. Test Ctrl+C in top and htop in both shells.
- [x] Package GNU groff for ASCII and UTF-8 terminals. Verify manual pages,
      tables, equations, diagrams, helper isolation and Ctrl+C in both shells.
- [x] Package man-db with GDBM and libpipeline. Verify lookup, keyword
      search, index updates under file sharing restrictions, UTF-8 pages
      and interactive pager cancellation in Fish and Bash.
- [x] Ship offline command manuals, including Git, Fish and GNU coreutils.
      Preserve both builtin and external pages. Test lookup, rendering and
      paging in both shells after extracting the archive to a new location.

## Release checks for each milestone

- [ ] Build from pinned upstream sources and run package-specific checks in
      an isolated prefix. Exercise both Fish and Bash without host tools on PATH.
- [ ] Check worker cleanup, persistent services and upgrades from the previous package.
      Recheck Java and Maven after SDK changes. Implement the documented
      lightweight latency protocol and installed `nxpool` upgrade-identity check.
- [ ] After tests pass, install into `nixspan_bin` and repeat smoke tests.
      Commit the recipes, SDK changes and tests with an English Conventional
      Commit message. Push and verify the remote revision.
