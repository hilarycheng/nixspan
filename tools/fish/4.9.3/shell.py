"""Build the upstream Fish command line and executor for the Windows console."""
from pathlib import Path
import json
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from build import FISH_SHA256, HERE, OUT, ROOT, TARGET, VERSION, cargo_target, unpack


def run(work, check):
    archive = f'fish-{VERSION}.tar.xz'
    unpack(work, archive, f'https://github.com/fish-shell/fish-shell/releases/download/{VERSION}/{archive}',
           FISH_SHA256)
    fish = work / f'fish-{VERSION}'
    shutil.copytree(ROOT / 'src/rust/posix', work / 'posix')
    for patch in ['cargo-windows.patch', 'shell-sdk.patch', 'shell-spawn.patch', 'shell-std.patch']:
        subprocess.run(['patch', '--batch', '--forward', '--fuzz=0', '-p1',
                        '-i', HERE / patch], cwd=fish, check=True)
    target, _, rust, env = cargo_target(work, fish)
    common = ['--locked', '-j1', '--target', TARGET, '--no-default-features']
    if check:
        subprocess.run(['cargo', 'check', *common, '--bin', 'fish'], cwd=fish, env=env, check=True)
        return

    output = subprocess.check_output(['cargo', 'build', *common, '--lib',
                                      '--message-format=json-render-diagnostics'], cwd=fish, env=env)
    deps = target / TARGET / 'debug/deps'
    libraries = {}
    for line in output.splitlines():
        event = json.loads(line)
        if event['reason'] == 'build-script-executed' and 'pcre2-sys' in event['package_id']:
            pcre = Path(event['out_dir']) / 'pcre2-32.lib'
        if event['reason'] == 'compiler-artifact':
            for path in map(Path, event['filenames']):
                if path.suffix == '.rlib' and path.parent in (deps, deps.parent):
                    libraries[event['target']['name']] = path
    # Keep the Rust linker on the build host. The final PE link uses the VM's Windows SDK.
    args = ['rustc', '--edition=2024', '--crate-type=staticlib', '--crate-name=fish_shell',
            '--check-cfg=cfg(apple,small_main_stack)', '--check-cfg=cfg(feature,values("localize-messages"))',
            '--print=native-static-libs', '--target', TARGET, *rust, '-Clto=fat',
            '-L', f'dependency={deps}', '-L', f'dependency={target}/debug/deps', '-L', f'native={pcre.parent}']
    aliases = {'std': 'nixspan_std', 'nix': 'nixspan_posix', 'libc': 'nixspan_libc'}
    for name in ['fish', 'fish_common', 'fish_widestring', 'fish_printf', 'fish_feature_flags',
                 'fish_wgetopt', *aliases]:
        args.extend(['--extern', f'{name}={libraries[aliases.get(name, name)]}'])
    shell = work / 'fish-shell.lib'
    subprocess.run([*args, HERE / 'main.rs', '-o', shell], cwd=fish, env=env, check=True)
    for path in [pcre, shell]:
        path.replace(OUT / path.name)


if __name__ == '__main__':
    if sys.argv[1:] not in ([], ['--check']):
        sys.exit('usage: shell.py [--check]')
    OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        run(Path(tmp), bool(sys.argv[1:]))
