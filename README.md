# Nixspan

Nixspan is a lightweight Unix-like environment for Windows 11.
It aims to keep shell startup, commands and prompt updates fast.

**Experimental · Windows 11 x64 only**

## Fish with Oh My Fish and Git

This replay compares Nixspan, MSYS2, Cygwin and WSL 2 (ext4).
Each terminal runs `cd nixspan`, `ls`, `git status` and `cd ..`.
The timer stops when the final prompt returns.

The final time for each platform is the median of 30 runs. Shell startup and warm-up are excluded.

https://github.com/user-attachments/assets/bf346e3d-f0e9-4708-b4e3-27bbb2d4da2b

## Project status

Fish is the main interactive shell. It supports tab completion and pipelines.
Bash is also available with GNU Readline.
Install Zsh with `pacman -S zsh`. Open `zsh.cmd` or type `zsh` in Fish or Bash.

The runtime supports a subset of POSIX for single-threaded programs.
Full job control is not yet available.

## Get started

Extract `nixspan-base-windows-x64.zip` and the matching `nixspan-repo-windows-x64.zip` into the same new folder.
Open `fish.cmd` and run `pacman -Sl` to list the [offline packages](docs/offline-packages.md).
The base alone includes GNU coreutils and the signed catalogue. Installing extra tools requires the repository ZIP.
Use `pacman -S git openssh htop` to install selected tools and `pacman -R htop` to remove one.

### Developer shell

Follow the [MINI build instructions](docs/offline-packages.md#assemble-and-verify) from a clean Linux checkout.
The controller builds Fish against the Nixspan Rust standard library on MINI Linux.
MINI Windows links the interpreter and runs the [installed shell checks](tests/README.md#fish-shell-checks).

Open PowerShell in the extracted installation and start a private Fish session.

```powershell
.\bin\fish.exe -N -P -i -C 'source /etc/fish/nixspan.fish'
```

Try a pipeline in Fish.

```fish
printf '%s\n' hello world | grep hello
```

See [Oh My Fish and Git setup](tests/README.md#windows-clients-and-oh-my-fish)
to try the theme in the video.

## How it works

The Fish console launcher `bin/fish.exe` uses the matching `bin/fish.nx.dll` interpreter.
Nixspan provides Unix interfaces for files, pipes and processes.
Native tools run on the Windows NT subsystem.

See the [design notes](DESIGN.md) and [runtime limits](tests/README.md#native-runtime-boundaries).

## Build

Run `./test.sh` for [full acceptance](docs/performance-acceptance.md).
Use `python3 -B tools/release.py build` to publish a verified release.
Standalone builds return 0 without writing to stdout or stderr on success.
Failures return a nonzero status and a short error.
The controller captures internal stage events and benchmark data.

## License

Nixspan uses the [MIT License](LICENSE). Third-party packages keep their own
licenses and copyrights.
