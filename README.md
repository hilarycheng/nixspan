# Nixspan

A fast, lightweight Unix-like environment for Windows 11.

Nixspan brings Fish, Bash and Unix command-line tools to Windows. Use Fish to
browse your files, run pipelines and see your Git branch in the prompt.
Fish is the main interactive shell.

**Experimental · Windows 11 x64 only**

## Fish with Oh My Fish and Git

This replay compares how long it takes to start Fish, enter a Git repository,
list files and run a Git query. Each step ends when the prompt is ready.

![Three terminals replay the same commands in Nixspan, MSYS2 and Cygwin.](docs/fish-demo.svg)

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
