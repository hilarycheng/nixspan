

https://github.com/user-attachments/assets/bf346e3d-f0e9-4708-b4e3-27bbb2d4da2b

# Nixspan

Nixspan is a lightweight Unix-like environment for Windows 11.
It aims to keep shell startup, commands and prompt updates fast.

**Experimental · Windows 11 x64 only**

## Fish with Oh My Fish and Git

This replay compares Nixspan, MSYS2, Cygwin and WSL 2. Each terminal starts
Fish, enters a Git repository, lists files and runs a Git query. Timing ends
when the prompt returns. We measured WSL 2 separately on its own ext4 filesystem.

https://github.com/user-attachments/assets/9fad3582-0107-476f-b57f-bed2d88c7d24

## Project status

Fish is the main interactive shell. It supports tab completion and pipelines.
Bash is also available with GNU Readline.

The runtime supports a subset of POSIX for single-threaded programs.
Full job control is not yet available.

## Get started

Build the [Fish libraries](tests/README.md#fish-shell-checks) on Linux.
Then [set up the Windows build tools](tests/README.md#upstream-sbase-checks)
and finish the Fish build on Windows.

Open PowerShell in the project root and start a private Fish session.

```powershell
.\build\clang\fish.exe -N -P -i -C 'source (path dirname (status fish-path))/share/nixspan/session.fish'
```

Try a pipeline in Fish.

```fish
printf '%s\n' hello world | grep hello
```

See [Oh My Fish and Git setup](tests/README.md#windows-clients-and-oh-my-fish)
to try the theme in the video.

## How it works

Fish runs as a Windows console program. Nixspan provides the Unix interfaces
that ported programs use for files, pipes and processes. Native tools run on
the Windows NT subsystem.

See the [design notes](DESIGN.md) and [runtime limits](tests/README.md#native-runtime-boundaries).

## License

Nixspan uses the [MIT License](LICENSE). Third-party packages keep their own
licenses and copyrights.
