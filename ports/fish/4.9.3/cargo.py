"""Cross-build locked Fish dependencies. Use --check-shell for the full Cargo diagnostic."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from build import FISH_SHA256, HERE, OUT, ROOT, TARGET, VERSION, cargo_target, unpack


def run(work):
    archive = f'fish-{VERSION}.tar.xz'
    unpack(work, archive, f'https://github.com/fish-shell/fish-shell/releases/download/{VERSION}/{archive}',
           FISH_SHA256)
    fish = work / f'fish-{VERSION}'
    for patch in ['cargo-windows.patch', 'common.patch', 'readable.patch', 'stdio.patch']:
        subprocess.run(['patch', '--batch', '--forward', '--fuzz=0', '-p1',
                        '-i', HERE / patch], cwd=fish, check=True)
    target, flags, rust, env = cargo_target(work, fish)
    common = ['--locked', '-j1', '--target', TARGET]
    crates = ['fish-widestring', 'fish-tempfile', 'fish-build-helper', 'fish-util', 'fish-common', 'pcre2']
    args = ['cargo', 'build', *common, '--message-format=json-render-diagnostics']
    # pcre2 belongs to the root fish dependency graph, outside the workspace.
    output = subprocess.check_output([*args, '-p', 'pcre2'], cwd=fish, env=env, text=True)
    for crate in crates[:-1]:
        args.extend(['-p', crate])
    output += subprocess.check_output(args, cwd=fish, env=env, text=True)
    deps = target / TARGET / 'debug/deps'
    libraries = {}
    for line in output.splitlines():
        event = json.loads(line)
        if '#pcre2-sys@' in event.get('package_id', ''):
            if event['reason'] == 'build-script-executed':
                archive = Path(event['out_dir']) / 'pcre2-32.lib'
            if event['reason'] == 'compiler-artifact':
                header = Path(event['manifest_path']).parent / 'upstream/include'
        if event['reason'] == 'compiler-artifact':
            for file in map(Path, event['filenames']):
                if file.parent in (deps, deps.parent) and file.suffix == '.rlib':
                    libraries[event['target']['name']] = file
    subprocess.run(['clang-11', '--target=' + TARGET, *flags, '-Os', '-I', header, '-c',
                    ROOT / 'tests/pcre2-test.c', '-o', work / 'pcre2-test.obj'], check=True)
    args = ['rustc', '--edition=2024', '--check-cfg=cfg(apple)', '--crate-type=staticlib', '--target', TARGET,
            *rust, '-Clto=fat', '-L', f'native={archive.parent}', '-L', f'dependency={deps}', '--print=native-static-libs']
    for crate in crates:
        name = crate.replace('-', '_')
        args.extend(['--extern', f'{name}={libraries[name]}'])
    subprocess.run([*args, ROOT / 'tests/fish-cargo.rs', '-o', work / 'fish-cargo.lib'],
                   check=True, env=env)
    for path in [archive, work / 'pcre2-test.obj', work / 'fish-cargo.lib']:
        path.replace(OUT / path.name)


if __name__ == '__main__':
    if sys.argv[1:] not in ([], ['--check-shell']):
        sys.exit('usage: cargo.py [--check-shell]')
    OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        if sys.argv[1:]:
            from shell import run as full_shell
            full_shell(Path(tmp), check=True)
        else:
            run(Path(tmp))
