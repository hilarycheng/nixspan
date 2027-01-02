# Nixspan 0.9.8 for Windows x64

MINI build `d47a0f11ae1f8674` uses source commit `4eee1ca3e17ab721bdb668cccb2e994316412c3a`.
Commit `dfa0339` changed acceptance tooling and documentation only.
The clean installation and upgrade matched on package versions, file ownership and content.
Interactive performance acceptance remains open for `git status`.

Extract the combined archive into a new local NTFS directory.
Alternatively, extract both split archives into the same new directory.
Open `fish.cmd` and run `pacman -Sl` to list the 54 available packages.
Run `pacman -S git zsh oh-my-fish` to install those optional packages.

## SHA-256

The combined archive contains the same files as the two split archives.
The manifest checksum covers the embedded `manifest.json`.

```text
41785b2247c165a3a5fe058983d73dffa388e90eba0ea8b7d651e0975310f663  manifest.json
40f9961b7d4232fba539f6602023624a9538377ccb806f17884a2cf54d89f36a  nixspan-base-windows-x64.zip
fb172e7962d474e5a4fc0c57141fa080c0804f5167ba5c69abdef0ae2a8a297a  nixspan-repo-windows-x64.zip
55f0e85f54a6196a8e82bdff01f565a5cd13c0d0947730a743a98c3e5b89e9bb  nixspan-0.9.8-base-repo-windows-x64.zip
```
