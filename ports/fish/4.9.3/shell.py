"""Build the upstream Fish command line and executor for the Windows console."""
from pathlib import Path
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import FISH_SHA256, HERE, OUT, ROOT, TARGET, VERSION, cargo_target, unpack


def run(work, check):
    archive = f'fish-{VERSION}.tar.xz'
    unpack(work, archive, f'https://github.com/fish-shell/fish-shell/releases/download/{VERSION}/{archive}',
           FISH_SHA256)
    fish = work / f'fish-{VERSION}'
    shutil.copytree(ROOT / 'src/rust/posix', work / 'posix')
    for patch in ['cargo-windows.patch', 'shell-sdk.patch', 'shell-spawn.patch', 'shell-std.patch',
                  'prompt-time.patch', 'session-memory.patch']:
        subprocess.run(['patch', '--batch', '--forward', '--fuzz=0', '-p1',
                        '-i', HERE / patch], cwd=fish, check=True)
    target, _, rust, env = cargo_target(work, fish)
    rust.append("-Ctarget-feature=+crt-static")
    env["RUSTFLAGS"] = " ".join(rust)
    if os.name == 'nt':
        # CreateProcess cannot run sh scripts directly. Delegate the original
        # version generator to the build host's Bash, only in this scratch tree.
        script = fish / 'build_tools/git_version_gen.sh'
        script.rename(script.with_suffix('.orig.sh'))
        launcher = work / 'version.exe'
        subprocess.run(['rustc', HERE / 'version.rs', '-o', launcher], check=True)
        launcher.rename(script)
        env.update(CC_x86_64_pc_windows_msvc='clang', AR_x86_64_pc_windows_msvc='llvm-lib')
        env['CFLAGS_x86_64_pc_windows_msvc'] = env['CFLAGS_x86_64_pc_windows_msvc'].replace('\\', '/')
        if config := env.get('NIXSPAN_FISH_VENDOR'):
            # Resolve cargo vendor paths relative to the config file.
            env.update(CARGO_HOME=str(work / 'cargo-home'), CARGO_NET_OFFLINE='true')
            config = Path(config).resolve(strict=True)
            import tomllib
            source = config.read_text(encoding='utf8')
            vendor = tomllib.loads(source)['source']['vendored-sources']['directory']
            directory = (config.parent / vendor).resolve(strict=True)
            (fish / '.cargo/config.toml').write_text(
                source.replace(json.dumps(vendor), json.dumps(directory.as_posix())), encoding='utf8')
    common = ['--locked', '-j2', '--target', TARGET, '--no-default-features']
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
                if path.suffix == '.rlib' and path.is_relative_to(deps.parent):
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
    if os.name == 'nt':
        # Use a response file to stay within the Windows command-line limit.
        for directory in sorted({p.parent for p in target.rglob('*') if p.suffix in ('.rlib', '.dll')}):
            args.extend(['-L', f'dependency={directory}'])
        response = work / 'rustargs'
        response.write_text('\n'.join([*args[1:], str(HERE / 'main.rs'), '-o', str(shell)]),
                            encoding='utf8', newline='\n')
        subprocess.run(['rustc', '@' + str(response)], cwd=fish, env=env, check=True)
    else:
        subprocess.run([*args, HERE / 'main.rs', '-o', shell], cwd=fish, env=env, check=True)
    for path in [pcre, shell]:
        path.replace(OUT / path.name)


if __name__ == '__main__':
    if sys.argv[1:] not in ([], ['--check']):
        sys.exit('usage: shell.py [--check]')
    OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        run(Path(tmp), bool(sys.argv[1:]))
