# Portable packages for Windows x64

## Use the prebuilt installation

Extract `nixspan-base-windows-x64.zip` into a new, short, local NTFS path owned by your Windows account.
Choose your own folder name. Open `fish.cmd` or `bash.cmd` directly inside it as an ordinary user.
The base includes the Nixspan runtime, Fish, Bash, pacman, GNU coreutils and the signed package catalogue.
Use `pacman -Sl` to list the catalogue immediately. Use `pacman -Q` to see what is installed.
No compiler, network access or MSYS2 installation is required.

To add tools, extract the matching `nixspan-repo-windows-x64.zip` into the same folder.
Both ZIPs extract directly into the chosen folder. Check for `repo\nixspan.db` alongside `bin`.
Keep the existing catalogue proof in `repo\proofs`. The two ZIPs share no files.
Releases from 095 onward need no initial sync. The repository ZIP provides the archives for installation.
Releases 093 and 094 still require an initial `pacman -Sy` after extracting their matching repository ZIP.

List available packages, search by name, inspect dependencies and install individual tools.

```sh
pacman -Sl
pacman -Ss git
pacman -Si htop
pacman -S procps-ng htop telnet
pacman -S git openssh oh-my-fish
pacman -S make pkgconf gawk
pacman -S rsync
pacman -S bash-completion
pacman -S zsh
pacman -S tmux
pacman -S byobu
pacman -S nano
pacman -S neovim
pacman -S python
pacman -S fd fzf dos2unix 7zip vim
pacman -Q
pacman -Qo /bin/ls.exe
```

Use `pacman -R htop` to remove htop. Use `pacman -S htop` to install it again.
Plain `-R` leaves dependencies installed. Use `pacman -Rs git` to also remove unneeded automatic dependencies.
Review the proposed changes before confirming. Keep all five preinstalled packages. Fish uses `uname` from coreutils when displaying errors.

Use `pacman -S nixspan-tools` to install the entire catalogue.
Removing this metapackage leaves its dependencies installed.
Remove individual packages with `pacman -R` after removing their dependents.
Close active tools before upgrading or removing them.

Restart Fish to load Oh My Fish. Both bundled themes work offline.
Use the first two commands to inspect the installation. The last two switch themes immediately.

```fish
omf --help
omf list
omf theme bobthefish
omf theme default
```

Run `omf search NAME` to search the package index. The first search needs access to the configured Git repositories.
Install trusted packages with `omf install NAME`. Their hooks run as your Windows account.
Use `omf update NAME` and `omf remove NAME` to manage your own packages.
Use pacman for the framework and bundled themes. The configured channel is `pacman`.
An installed theme still loads when its repository becomes unavailable.

The Fish profile registers the installed function paths without interpreting double slashes as local paths.
The index reader streams filenames to GNU Awk to avoid the Windows command line limit.
The shell's regular `awk` and its working directory restrictions are unchanged.

This portable Fish profile explicitly loads `/home/.config/fish/config.fish`.
It uses `-N`, so avoid relying on universal variables.
The launcher starts with `/bin` on PATH. Add trusted search directories in your personal profile.
Fish loads the full Git completion script when you press Tab or run `complete -C`.
Typing `git gc` with autosuggestions enabled no longer starts that script's search for `git-*` commands.
Your own completion files under `/home/.config/fish/completions` still take precedence.
Keep personal themes under `/home/.config/omf`.
Back up `home`, `etc/fstab` and `etc/nixspan.conf` before moving to a fresh base.

Restart Bash after installing `bash-completion`.
The initial `/home/.bashrc` loads completions for interactive sessions.
Pacman never replaces this personal file. Keep its initialization if you migrate a previous home.
GNU Awk reads the completion helpers through Nixspan paths. Your usual `awk` command remains unchanged.

After installing Zsh, open `zsh.cmd` or type `zsh` in Fish or Bash. Use `exit` to return.
The initial `/home/.zshrc` enables history and completion. Its home prompt reads `nixspan:~%`.
The name comes from the SDK display identity. Windows still checks permissions using your account.
Use Tab to complete, Up to recall and Ctrl+A or Ctrl+E to move across the line.
Home, End, Delete and Ctrl+Left or Ctrl+Right also work in Windows terminals.
When moving an existing profile, merge the new key bindings into your own `.zshrc`.
The package includes built-in modules and matching Zsh 5.9.2 functions under `/usr/share/zsh`.
Removing Zsh keeps your profile and history. The default shell remains unchanged.

In Telnet character mode, Ctrl+C goes to the remote host.
Press Ctrl+] to open the local `telnet>` prompt. Type `quit` and press Enter to disconnect.
The single-key `e` command still works.

Run `tmux new -s work` to start a session. Press Ctrl+B, then D to detach.
After closing the original terminal, open Fish or Bash from the same installation.
Use `tmux attach -t work` to reconnect. Exit the last pane to stop the server.
Each server uses a local worker job with a 16-process limit and a 256 MiB budget.
Panes use Windows pseudoconsoles. Bash and Fish can start a pane directly.
Other commands run through Bash. Use `tmux kill-session -t work` to close all panes in that session.

### Byobu

Install `byobu` from the matching base. Run `byobu` or `byobu-tmux` from Fish or Bash.
Press F2 for a window and F3 for the previous window.
Shift+F2 splits a pane. Shift+F3 switches panes. F6 detaches.
Close the terminal and run `byobu` again in the same installation to reconnect.
Exit each pane to finish. Byobu uses a separate tmux socket directory under `/tmp/byobu`.
It leaves shell startup files alone.

The first launch seeds `profile.tmux` in the Byobu configuration directory if missing.
The profile loads upstream key bindings and uses tmux formats for the clock, session and pane count.
This keeps status refreshes inside the running server and avoids extra processes.
Upstream may warn about the 16-process limit. The job limit still applies.
Press F9 for the upstream configuration menu. Use Tab, the arrow keys, Space and Enter to apply changes.
Exit all panes and start a new session to reload the profile.
The native status line uses the date, time and session toggles. Other Linux monitors remain inactive.
The key binding page sets the control prefix. F12 remains available.
Use Esc to leave a menu. Ctrl+C interrupts the configuration program and restores the terminal.
Screen and automatic login hooks are outside this package.

For packaging, put [Byobu 7.25](https://deb.debian.org/debian/pool/main/b/byobu/byobu_7.25.orig.tar.gz)
in `build/win-tools-src`. The [recipe](../tools/packages/build_byobu.py) pins its SHA-256.
Run `python -B tests/lifecycle/byobu.py build/pooltest-example` against a disposable Full installation.
The test uses real function keys and checks for open images and locks after the last pane closes.
It also changes the date and prefix through F9, restarts the server and tries the new prefix.

## Terminal manuals

Install `man-db` for offline manuals. Pacman also installs groff, gzip and less.
The reader supports section numbers, path lookup and local files.
Run `mandb -q` after adding or removing packages to refresh keyword search.

```sh
pacman -S man-db
man groff
man -w 5 manpath
man -l /usr/share/man/man1/groff.1
mandb -q
whatis groff
apropos formatter
```

Press `q` to leave less. Use `man -P cat groff` for plain text.
Set `MANWIDTH` to override the column count. Set `MAN_KEEP_STDERR=1` to show groff diagnostics.
The Bash entry point runs the upstream Native lookup engine with `-w`.
It passes filenames to the installed groff and less through the shell's console adapters.
Piped output uses plain UTF-8. Pager environment variables never run shell commands.
The supported option set appears in `man --help`.

The Native tools link GDBM and libpipeline statically. They run under the current user.
The index lives under `/var/cache/man` in the installation. Rebuild it with `mandb -qc`.
Only mandb and lexgrog need a 16-process job for their page readers.
They share a 256 MiB aggregate limit and inherit the existing per-process limit.
Neither tool can detach a service. The other database tools keep single-process jobs.

Place the original man-db 2.13.3, GDBM 1.26 and libpipeline 1.5.8 archives in `build/win-tools-src`.
Use the upstream tarballs from the Debian pools for [man-db](https://deb.debian.org/debian/pool/main/m/man-db/),
[GDBM](https://deb.debian.org/debian/pool/main/g/gdbm/) and [libpipeline](https://deb.debian.org/debian/pool/main/libp/libpipeline/).
Add [pkgconf 3.0.11-1](https://repo.msys2.org/msys/x86_64/pkgconf-3.0.11-1-x86_64.pkg.tar.zst) for configure on Windows.
The port recipes verify the archives with SHA-256. The host pkgconf stays in the temporary build directory.

### Offline command reference

Full includes the command manuals and their search index.
On Base, install the separate data package to pull in the reader automatically.

```sh
pacman -S nixspan-man-pages
mandb -q
man 7 nixspan
man ls
man git-status
man 1 echo
man 1fish echo
whatis ls
```

Use section `1fish` when a Fish builtin shares its name with an external command.
Upstream manuals may describe options outside the scope of the Windows port.
Installing the manuals does not install every command they document.

The Windows recipe reads the original tool archives under `build`.
Use [sources.txt](../ports/manuals/sources.txt) for paths and SHA-256 hashes, including Debian's original release archives.
Retain the Bash, Fish, coreutils, Git, htop and OpenSSH inputs in their build locations.
Place [Git manuals](https://www.kernel.org/pub/software/scm/git/git-manpages-2.56.1.tar.xz)
and [GNU Make](https://ftp.gnu.org/gnu/make/make-4.4.1.tar.gz) under `build/win-tools-src`.
Run `python.exe -B ports/manuals/fish.py --list-inputs` with the Fish source archive present.
Save those distributions in `build/win-tools-src/sphinx` under their original filenames.
The recipe checks them against Fish's lockfile and uses them in a temporary directory.
Perl generates the curl and wget pages. The installed documentation needs neither Perl nor Sphinx.

### Terminal typesetting

For direct typesetting, install `pacman -S groff less`.
Both Fish and Bash accept the same paths.

```sh
groff -Tutf8 -P-cbu -t -mandoc /usr/share/man/man1/groff.1 | less
```

Choose `-Tascii` for ASCII. Omit `-P-cbu` to preserve terminal formatting.
Use `pic -n input.pic | groff -Tutf8` for simple diagrams without line thickness instructions.
This package contains groff, troff, grotty, tbl, preconv, eqn, pic and soelim.
It includes their manual pages, terminal fonts and macros. It omits print devices and external spoolers.

The Native adapters launch Windows console binaries built from GNU groff 1.25.0.
Only the installed groff driver receives a 16-process job with a 256 MiB aggregate limit.
The driver resolves seven fixed sibling names and passes only the three standard streams to each stage.
No shell or working-directory search selects these helpers.
The individual console tools keep their single-process jobs.
The launcher supplies the installed font and macro paths. There is no MSYS2 runtime dependency.

Put [groff 1.25.0](https://deb.debian.org/debian/pool/main/g/groff/groff_1.25.0.orig.tar.gz) in `build/win-tools-src`.
The [Windows recipe](../ports/groff/1.25.0/build.sh) checks the source archive before extracting it.
Run `python -B tests/lifecycle/groff.py build/pooltest-example` on a disposable Full installation.
The test uses a private terminal and checks that all pipeline images become replaceable after Ctrl+C.

## Scope

Native commands pair a signed-package executable stub with a matching `.nx.dll`.
Some commands start a separately packaged Windows console program under `ports`.
The `ping` and `tar` bindings use Windows inbox programs.
The coreutils and procps-ng packages contain selected commands.
See the [coreutils recipe](../ports/coreutils/9.7/build.sh) for the exact list.
The process view and signal targets reflect the current Nixspan session.
Windows still checks the account token and file permissions.

Coreutils 9.7-5 includes 88 GNU programs. The split base already includes this package.
Use `/bin/test` to select the GNU utility explicitly. Shell builtins can take precedence.
The `logname` command requires a terminal. The displayed account is the Nixspan session identity.
Use `dd conv=fdatasync` for a file flush. Direct and synchronous open flags are unavailable.
GNU `install` copies files and creates directories. Unix modes do not replace Windows ACLs.
The ordinary worker limit still applies, and this package supplies no external `strip` command.
GNU `expr` requires a `size_t` that fits in an unsigned long. Windows x64 uses different widths.

GNU Make uses the bundled Bash for `/bin/sh`. Start with `make -j2`.
The Windows job allows up to 16 processes including Make, shells and helpers.
Recursive Make does not share parallel slots through a jobserver.
Output synchronization is unavailable. The package does not include a compiler.

Rsync 3.5.2 supports local synchronization and transfers through the bundled OpenSSH client.
Each rsync job allows up to 16 processes including transport helpers.
Use `rsync -rt --dry-run source/ destination/` to preview a copy.
The build omits ACLs, extended attributes and character set conversion.
Ownership and permissions follow the Nixspan single-user model.
Rsync daemon mode and arbitrary remote server versions remain unverified.

OpenSSH 10.6p2-3 links the SDK build of zlib. Compression remains off by default.
Use `ssh -C`, `sftp -C`, `scp -C` or `rsync -e 'ssh -C'` to request it.
The server must offer a compatible algorithm. These options retain normal host key checks.
Inspect the client preference with `ssh -G -T -o Compression=yes -F /dev/null localhost`.
OpenSSH 10.6p2 prints `compression UNKNOWN` with `-G -C` alone.
Its short option stores 1, while the configuration printer recognizes 2 for delayed compression.
Use `ssh -vv -C` to check the negotiated algorithms on an actual connection.
The loopback tests check the negotiated algorithm after login and compare the received files byte for byte.

Use `gawk` for GNU extensions including CSV mode. The `awk` package provides One True AWK.
GNU Awk runs as a single process without loadable extensions or shell pipelines.

GNU nano uses the SDK build of wide-character ncurses with built-in terminal descriptions.
Use Ctrl+F to search, Ctrl+S to save and Ctrl+X to exit.
The package omits nanorc configuration, syntax highlighting and translated messages.

The `fd`, `fzf`, `dos2unix` and `7zip` packages use Windows console clients.
Use relative paths or Windows paths with these tools.
The `7z` command can create and extract 7z archives. This build omits the RAR decoder.
Vim locates its console runtime under `ports/vim91` after relocation.

Install `vi` for the SDK build of Vim 9.1.1230. It shares runtime data with the Windows console build.
The `vi` package depends on `vim`. Removing only `vi` keeps the console editor and its runtime.
The native build uses wide ncurses, built-in terminal descriptions and the ordinary one-process worker.
It omits the GUI, clipboard, embedded terminal, asynchronous timers and language interpreters.

Use `git -c core.editor=vi commit` for one commit. To keep the choice in this repository, run `git config core.editor vi`.
Type `i` to start editing. Press Escape, type `:wq` and press Enter to save.
Use `:cq` to cancel the commit with a nonzero exit status.
To recover edits from a swap, use `vi -r 'file name'`. Check the recovered text before saving.
On a custom NTFS mount, use `vi '/projects/test file.txt'`, `vim` or `nvim` with the same operand.
Fish 4.9.3-9 and Bash 5.3.20-9 translate complete mount operands for the bundled Windows editors.
The longest matching mount wins. Keep each component explicit and use forward slashes.
The launcher rejects ambiguous components such as `..` on these mounts.
It leaves command strings like `-c /projects` alone. Editor commands and scripts use the editor's own path syntax.
Relative paths still work after `cd /projects`. These changes leave other Windows console clients alone.

Pacman 7.1.0 and libalpm 16 run on the Nixspan SDK.
The port confines changes to the current user's prefix.
The synthetic UID remains 65534. Keep the installation private to your account.
The repository architecture is `nixspan_x86_64_v1`.
Nixspan checks Ed25519 proofs in `repo/proofs` for package and database files.
Keep the proofs and configuration intact. External mirrors, hooks, install scripts and arbitrary local packages are disabled.
A hash list only checks transfer integrity. Distribute the base through a trusted channel.

Run `pacman -Syu` to refresh the bundled database and apply available local upgrades.
This command never fetches a newer base.
A locked installation target blocks the transaction before replacement.
Power loss during an upgrade can still require a fresh extraction.
Install a new base into an empty directory.

### Updating an existing offline catalogue

Use a fresh installation unless the release notes explicitly support the installed version.
Release 091 supports the package update from 090 Full. The four base packages are byte-identical.
Keep a separate backup of the entire old installation before updating.
Close all shells, editors and tmux sessions. Extract the new ZIP separately.
Move the old `repo` directory aside. Copy the complete new `repo` directory into the old prefix.
Never merge the two directories. Leave `etc`, `home`, `var` and the base launchers alone.
Start one shell in the old installation and run `pacman -Syu`.
Run `mandb -q` to refresh manual searches. Check `pacman -Q nixspan-man-pages` and `man 7 nixspan`.
The embedded manifest describes the original ZIP. Query pacman for the installed versions.

Pacman authenticates its existing sync database before it fetches the replacement.
The builder retains the verified signature of the previous database alongside the new signatures.
It never copies older proof directories. Skipping releases can leave the installed database without a matching proof.
If verification fails, preserve the error and use a fresh extraction or the complete backup.
Never delete a live lock or disable signature checks.

Run the upgrade test against two compatible release folders on the Windows builder.
It uses disposable copies. It checks both shells, file ownership, mount settings, cancellation and file locking.

```cmd
python -B tests/lifecycle/upgrade.py build/releases-090 build/releases-091
python -B tests/lifecycle/pacman.py build/pooltest-base-091 --packaged
```

The second test requires the builder's signing setup and OpenSSL on its build PATH.
It tests dependency conflicts, existing files, locked readers, corrupted archives and untrusted signatures.
The session can briefly retain a file lock after a shell exits.
Wait for the old session to close before replacing its tools.

## Assemble and verify

Build the SDK, runtime, shells and clients on Windows x64.
Use a short checkout path without spaces. Run the build from its root as an ordinary user.
Prepare the [Windows build tools](../tests/README.md#upstream-sbase-checks), Python 3.12, OpenSSL CLI and Rust for Windows.
Use the Visual Studio x64 build environment and the Clang toolchain selected by `llvm.cmd`.
The build uses MSYS2 for host tools. The release checks installed images for unexpected runtime imports.

Populate the source caches in `build/upstream` and `build/win-tools-src` from the pinned inputs in the recipes.
Include the host archives listed in [packages.sh](../tools/host/packages.sh) and [make-patch.sh](../tools/host/make-patch.sh).
Supply the matching vendored Cargo sources for Fish in `build/fish/offline/config.toml`.
Use `NIXSPAN_FISH_VENDOR` to select another vendor configuration.
The package build runs Cargo offline. It does not fetch missing crates.

```cmd
set NIXSPAN_RELEASE_TAG=local01
llvm.cmd packages
```

This command builds the packages and tests both the combined installation and the split ZIPs.
The tag selects `build/pooltest-base-local01` for staging and `build/releases-local01` for the combined builder release.
Distribute the two ZIPs in `build/releases-local01-split`.
Choose a fresh tag each time or omit it for a UTC timestamp.
Recipes use the Windows processor count for supported parallel builds.

The first run creates the repository signing key before compiling pacman.
Keep `build/signing/repository.pem` on the builder and back it up privately.
Reuse the original key when publishing packages for an existing base.

To assemble and retest existing build outputs, use fresh output directories.

```cmd
python -B tools/packages/release.py build/pooltest-package --output build/releases
python -B tests/lifecycle/release.py build/releases
```

The second command validates the checksums and extracts the actual ZIP into a disposable path containing spaces.
It installs the catalogue through pacman and exercises Fish and Bash without host utilities on PATH.
The suite also checks interactive Ctrl+C, package ownership, client loopback transfers and shell cleanup.
The Windows builder's Python needs Paramiko for the SSH test peer. Neither ZIP includes that dependency.
Both the Base installation test and the relocated Full test use temporary keys on loopback.
Fish and Bash must reject unknown hosts and complete authenticated SSH, SFTP and SCP transfers.
Git must clone, fetch, pull and push over SSH. The test compares commit IDs and binary content in both directions.
The jq tests require the matching source archive on the build host.
The separate `nixspan-bootstrap-packages.zip` contains the builder's signed base packages.
The combined archive remains the builder input for the following exports.

## Separate base and repository

Use a verified combined release and a fresh output directory under `build`.
The builder checks the public key against the trusted release key. Splitting requires no new signatures.
Existing package binaries, archives, repository database and signatures stay unchanged.

```cmd
python -B tools/packages/split.py build/releases-combined-096 build/releases-096
python -B tests/lifecycle/split_packages.py build/releases-096
python -B tests/lifecycle/sdk_session.py build/releases-096
```

The builder probes Fish startup before installing the signed coreutils package through pacman.
Only the startup probe retries a daemon connection failure. The builder never retries a package transaction.
It keeps the populated sync database and its proof in the base so both shells can list packages immediately.
The manifest lists the initial installation under `preinstalled`. Coreutils also stays available for reinstallation in the catalogue.
The test requires host Python with Paramiko and temporary loopback connections.
It checks the first `pacman -Sl` in `fish.cmd` against every package name and version before any sync.
It also checks standalone queries, missing proofs, selective installation, later sync, dependency checks and removal.
It runs Git over SSH in both shells after removing an unrelated tool, then restores the five preinstalled packages.
Copy both ZIPs, `manifest.json` and `SHA256SUMS` into the local `dist` release folder after verification.
Use the combined release as the input for subsequent builder operations such as `--reuse`.

## Optional preinstalled archive

After the release tests pass, run this command once on the Windows builder.

```cmd
python -B tools/packages/preinstall.py build/releases
```

The helper installs the signed offline catalogue using pacman and restores the original home, cache, logs and temporary directory.
It extracts the resulting archive elsewhere and checks package versions, executable names, pacman, Git, tmux and Fish prompts.
Only the shell startup probe retries if the daemon is unavailable. Package transactions run once.
The helper adds the full archive to SHA256SUMS after testing both SSH prompt detection paths.
Users can extract `nixspan-full-windows-x64.zip` alone and open `fish.cmd` or `bash.cmd`.

## Refresh the defaults of an existing release

Use a trusted builder directory, never a user's live installation.
For a launcher or default profile change, reuse the original signed packages without rebuilding executables.

```cmd
python -B tools/packages/refresh.py build/releases-073 build/releases-074
```

The output directory must be new. The helper validates the source archives and seeds the default profile.
It installs the catalogue via pacman, repacks the full ZIP and checks it after relocation.
It leaves the original release, signing key, package versions and user profiles untouched.

To enter Fish directly over Windows OpenSSH, extract the full ZIP under the current Windows user profile.
Request a terminal on the client and adjust the folder to match the extracted version.

```sh
ssh -t your-host 'cmd /d /c %USERPROFILE%\NX074\nixspan\fish.cmd'
```

Run `hostname -s` to check the short name. Use `exit` to close the SSH session.

## Installed scripts

Fish and Bash can run an extensionless script installed in `bin` by its command name.
The same file is visible through `/bin` and `/usr/bin`.
An existing `.exe` takes priority. An invalid image never selects a script as a fallback.
Use command names with 1 to 64 ASCII letters, digits, hyphens or underscores.

Use `#!/bin/sh`, `#!/bin/bash`, `#!/bin/sh -e` or `#!/bin/bash -e`.
The corresponding `/usr/bin` spellings also work.
Only a direct shell shebang accepts `-e`. The interpreter receives the script path and each argument separately.
The `env` form accepts a single supported interpreter name without flags.
Use the matching Python package for Python scripts.
Keep installed scripts as regular files without additional links.
The launcher checks Windows read and execute access at each invocation.

Run `python -B tests/lifecycle/scripts.py build/pooltest-example` against a disposable Full installation.
The test creates and removes private command fixtures there.

## Bash resource queries and nested commands

Run `bash -c 'ulimit -n; ulimit -u; ulimit -f'` from either launcher.
The first value is the descriptor table size. The second reports the current Windows job's process limit.
It includes the processes already in the job. Filesystem constraints still apply when Bash reports unlimited file size.
This SDK only accepts unchanged limits through `setrlimit`.
Separate Unix data and stack resource limits remain unsupported.

An installed Bash can keep its own session when executing the same locked shell image.
Nested scripts can therefore start tmux and reconnect after the launcher exits.
The extra session data is private to that handoff. Ordinary command maps and worker messages retain their existing formats.

## Neovim

The neovim package includes the SDK launcher, a Windows console build, LuaJIT, win32yank and seven Tree-sitter parsers.
Use `nvim` from the matching Fish or Bash installation. Keep user configuration in `/home/.config/nvim/init.lua`.
Run `nvim --headless -u NONE -i NONE -c 'lua print(jit.version)' -c 'qa!'` to check the Lua runtime.

The console process uses a Windows job limited to 16 processes and 256 MiB.
Closing its job terminates any remaining helpers. Child jobs and the embedded terminal use Windows commands.
The editor receives the configured home and installation-local temporary directory.
The adapters leave the Windows token and file permissions unchanged.

## CPython

Install the python package from the matching base. It includes CPython 3.14.11 and its standard library.
Revision 2 adds the built-in `_snack` extension and the matching `snack.py`.
Build [S-Lang](../ports/slang/2.3.3/build.sh) and [newt](../ports/newt/0.52.25/build.sh) before CPython.
Place [slang2](https://deb.debian.org/debian/pool/main/s/slang2/slang2_2.3.3.orig.tar.xz)
and [newt](https://deb.debian.org/debian/pool/main/n/newt/newt_0.52.25.orig.tar.xz) archives in `build/win-tools-src`.
The recipes pin SHA-256 values and compile unchanged sources against the SDK.
S-Lang uses the terminal descriptions from ncurses. The console adapter preserves the configured interrupt character.
Neither S-Lang nor newt adds a background service.

Run `python -B tests/lifecycle/console_modes.py build/pooltest-example` to test noncanonical input in both shells.
The test covers custom and disabled interrupt characters, queued input and restoration through a second descriptor.
Both `python` and `python3` run Native executables built with the SDK.
The bundled shell adapters recognize Python shebangs, including `#!/usr/bin/env python3`.

```sh
python3 --version
python3 -c 'import sqlite3, ssl; print(sqlite3.sqlite_version, ssl.OPENSSL_VERSION)'
python3 -m venv --copies --without-pip env
env/bin/python -c 'import sys; print(sys.prefix)'
```

The interpreter supports statically linked modules. Windows PYD and Linux SO files cannot load.
Use copies for virtual environments. The 32 MiB worker limit can prevent ensurepip and pip from importing their dependencies.
Pip installation and Python threads remain unsupported. The session pool keeps its existing memory budget.
A Python job can contain up to 16 processes.
Subprocess cancellation uses handles retained for the original child. It does not reopen caller-supplied process IDs.
The build uses the matching Windows host interpreter for generators and source-checked bytecode.
It retains the target sources and uses portable filenames in tracebacks.

### Install a local Python library

Use `pacman -S python-installer` for the offline installer. It pulls in the matching Nixspan Python.
The following example works in Fish or Bash without network access.
Use a new environment name. A project directory mounted through `etc/fstab` also works.

```sh
python3 -B -m venv --copies --without-pip 'project env'
nxwheel 'project env' /usr/libexec/nxwheel/packaging-26.4-py3-none-any.whl
'project env/bin/python' -B -c 'import packaging; print(packaging.__version__)'
```

The example prints `26.4`. The global interpreter and other environments do not gain this package.
Use trusted `py3-none-any` library wheels. Verify their source separately.
RECORD checks detect mismatched contents but cannot authenticate the publisher.
Install dependencies individually. The command does not resolve them or download anything.
It excludes native extensions, entry points, installation schemes under `.data` and startup `.pth` files.
Use a fresh environment for upgrades. Existing top-level modules and package directories block installation.

The package contains [PyPA installer 1.1.0](https://pypi.org/project/installer/1.1.0/)
and the [packaging 26.4 wheel](https://pypi.org/project/packaging/26.4/).
Place `installer-1.1.0.tar.gz` and `packaging-26.4-py3-none-any.whl` under `build/win-tools-src`.
The builder verifies the pinned SHA-256 values and excludes the Windows launchers.
Run `python -B tests/lifecycle/wheels.py build/pooltest-example` in a disposable full installation.
These tests stage a private project mount, restore its original fstab and check for leftover files.

## Reuse packages from a previous builder release

Use this only for a compatible SDK with unchanged dependency packages.
Build the SDK, runtime, shells, coreutils, Python and editor first.
Rebuild Git and Zsh against the current SDK. Both link it statically, even with `--keep-tools`.
The builder needs the same private signing key and pinned certificate bundle.
The signed database, archive proofs, SHA-256 digests, architecture, runtime dependency and Native pairs are checked again.
The runtime provides `nixspan-sdk-abi=1`. Packages requiring newer behavior also specify a minimum runtime version.
When upgrading from runtime 1-4, the builder verifies the existing archives before migrating their dependency metadata.
It increments each affected package release and signs the new archive. Other compatible archives retain their original signatures.
Use a new prefix. Never merge the two repositories.

```cmd
python -B tools/packages/release.py build/pooltest-base-076 --output build/releases-076 --reuse build/releases-075
python -B tools/packages/preinstall.py build/releases-076
```

After clearing build caches, add `--keep-tools` to `--reuse` only for a compatible signed builder release.
The builder checks exact versions for coreutils, Byobu, Python, Neovim and ca-certificates.
It takes the base launchers from current build outputs.
Rebuild OpenSSH, rsync, tmux, terminal Vim, groff and man-db before packaging the manuals and Oh My Fish.
The terminal Vim recipe is `ports/vim/9.1.1230/native.sh`. Build ncurses and libm first.
OpenSSH needs both OpenSSL and the SDK zlib from the libarchive build.
Keep the OMF and default theme archives from [the pinned inputs](../ports/fish/4.9.3/interop.py) under `build/interop`.
Keep the matching `build/win-tools-src/bobthefish.tar.gz`. The builder verifies all three SHA-256 hashes.
Keep both original ZIPs for bootstrap packages and the base. Keep the signing key on the Windows builder.

The preinstallation check installs, queries and removes Python and Neovim before installing the complete catalogue.
It runs the interpreter and editor checks again in the relocated full installation.

## Session startup and foreground cancellation

Release 097 includes Fish 4.9.3-9, Git 2.56.1-3 and Zsh 5.9.2-3.
It keeps runtime 1-11, Bash 5.3.20-9 and coreutils 9.7-5.
The signed Fish package includes the working directory and reconnect fixes from 096.1.
The launcher opens `bin\fish.exe`. Point shortcuts for the new installation at `fish.cmd`.
Git now handles repeated repacks on local NTFS. Zsh can take control of a foreground pipeline started from Fish.
Native modules link libc statically. Existing modules retain their original libc until rebuilt.
Use a new directory for both ZIPs. See the [SDK checks](../tests/README.md#posix-sdk-and-packaged-shells)
and [interactive shell tests](../tests/README.md#interactive-fish-git-and-zsh).

Build the runtime and shell archives first. Run these checks on the Windows builder.
Use an isolated full installation under `build/pooltest-*`.

```cmd
llvm.cmd slow-start
python -B tests/lifecycle/interrupt.py build/pooltest-full owners
python -B tests/lifecycle/interrupt.py build/pooltest-full
python -B tests/lifecycle/tmux.py build/pooltest-full
```

The first check builds separate test launchers under `build/clang/slow-start`.
It delays the start of the real session daemon by 5.2 seconds.
Fish and Bash each run a command in a fresh installation.
The connection budget starts again after successful process creation.
The handshake timeouts remain unchanged. The test delay never enters the packaged launchers.

The owner test repeatedly interrupts two parallel Make recipes and runs Git in the same terminal.
It checks both output locks, the exit status, worker turnover and idle handle counts.
Windows notifies the pool when a helper's owner exits.
The pool cancels that job through its existing handle and drains the callback before reusing the slot.
Detached tmux servers retain their separate lifetime.
Windows can still delay image loading and file release during cold startup.

### Locks after a command exits

Runtime 1-10 watches the leased worker process to release its executable and DLL handles after exit.
For helper jobs it first checks whether the job still has active processes.
If one process remains, it waits briefly and checks again. It never treats a timer as evidence of exit.
Existing cleanup handles busy jobs, unavailable watches and detached tmux servers.
The pool drains callbacks before reusing a lease slot or closing the watched handles.
This change keeps the same Windows tokens, access checks and job limits.

Use a fresh installation for 092. Replacing only the 091 repository leaves its previous runtime installed.
See the [Windows measurements](execution-performance.md) for the lock tests and prompt timings.
