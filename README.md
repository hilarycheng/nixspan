# Nixspan

A fast, lightweight Unix-like environment for Windows 11.

Nixspan brings Fish, Bash and Unix command-line tools to Windows. Use Fish to
browse your files, run pipelines and see your Git branch in the prompt.
Fish is the main interactive shell.

**Experimental · Windows 11 x64 only**

## Fish with Oh My Fish and Git

This test measures how long it takes to start Fish, enter a Git repository,
list its files and ask Git where it stores the repository data. Each step
includes the time it takes for the prompt to return.

![Three terminals replay the same commands in Nixspan, MSYS2 and Cygwin.](docs/fish-demo.svg)

[Open the asciinema replay file](docs/fish-demo.cast). To play all three terminals
together, run `asciinema play docs/fish-demo.cast` from the project root with
[asciinema](https://docs.asciinema.org/) installed.

Both replays use measured times and sample text. The file list is shortened.

| Time in seconds | Nixspan | MSYS2 | Cygwin |
| --- | ---: | ---: | ---: |
| Start Fish and load Oh My Fish | 0.433 | 2.014 | 1.779 |
| `cd nixspan` | 0.622 | 2.715 | 2.610 |
| `ls` | 0.597 | 3.537 | 3.618 |
| Git lookup | 0.588 | 3.022 | 3.193 |
| **Replay total** | **2.239** | **11.287** | **11.201** |

<details>
<summary>How we measured the times</summary>

We ran each shell separately on the same Windows 11 machine. All three used
Fish 4.9.3, the default Oh My Fish theme and the same Git for Windows 2.56.1
executable. We used a local Nixspan build and a clean sample repository with
101 tracked files.

We changed the order in each of three rounds. Each step ends when the next
prompt is ready, including the time spent checking Git. The first step starts
when Windows launches Fish. The other steps start when we send the command.

Each row shows the median of three runs. The replay adds the unrounded medians.
These results describe this setup. Other machines, repositories and themes
can give different results.

</details>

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
