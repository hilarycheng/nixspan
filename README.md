

https://github.com/user-attachments/assets/6c18293d-74b5-4224-a31e-589fb7cfb790

# Nixspan

Nixspan is a lightweight Unix-like environment for Windows 11.
Its goal is to make everyday shell work fast, from starting a shell to
running commands and refreshing the prompt.

**Experimental · Windows 11 x64 only**

## Fish with Oh My Fish and Git

This replay compares how long it takes to start Fish, enter a Git repository,
list files and run a Git query. Each step ends when the prompt is ready.

[![Play the Fish comparison on Nixspan, MSYS2 and Cygwin](docs/fish-demo.svg)](docs/fish-demo.mp4)

## Project status

Fish supports interactive editing, tab completion and pipelines. Bash also
runs with GNU Readline. The runtime supports a subset of POSIX and targets
single-threaded programs. Full job control is still missing.

## Get started

Building from source takes a Linux build host for the Fish libraries and
Windows for the final build. Follow the [Fish build steps](tests/README.md#fish-shell-checks)
and the [Windows tool setup](tests/README.md#upstream-sbase-checks).

After building Fish, open PowerShell in the project root and start a private session.

```powershell
.\build\clang\fish.exe -N -P -i -C 'source (path dirname (status fish-path))/share/nixspan/session.fish'
```

Try a pipeline in Fish.

```fish
printf '%s\n' hello world | grep hello
```

See [Oh My Fish and Git setup](tests/README.md#windows-clients-and-oh-my-fish)
to try the theme shown above.

## How it works

Fish runs as a Windows console program. Nixspan provides the Unix interfaces
that ported programs use for files, pipes and processes. Native tools run on
the Windows NT subsystem.

See the [design notes](DESIGN.md) and [runtime limits](tests/README.md#native-runtime-boundaries).

## License

Nixspan uses the [MIT License](LICENSE). Third-party packages keep their own
licenses and copyrights.
