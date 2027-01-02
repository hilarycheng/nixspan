"""Run on the release controller without a VM or build cache."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tests/quiet.py'))['run'](__file__)

from contextlib import chdir
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import subprocess as sp
import sys
import tarfile
from tempfile import TemporaryDirectory
from time import monotonic
from types import SimpleNamespace
import unittest
from unittest.mock import patch
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import release
sys.path.insert(0, str(ROOT / "tests/lifecycle"))
import developer_repo
import prompt_probe
from packages.acceptance_run import Acceptance
from packages import build_error, mini, rules, sign, upstream


class Upstream(unittest.TestCase):
    source = b'--- a/src/main.c\n+++ b/src/main.c\n@@ -1 +1 @@\n-old\n+new\n'
    build = b'--- a/Makefile\n+++ b/Makefile\n@@ -1 +1 @@\n-CFLAGS=-O1\n+CFLAGS=-O2\n'

    def test_build_only(self):
        patches = upstream.enforce([('ports/sample.patch', self.build),
                                    ('ports/build.sh', b'cc src/main.c -o tool\n')])
        self.assertEqual(patches, {'ports/sample.patch': upstream.fingerprint('ports/sample.patch', self.build)})
        for bad in (self.source, self.build + self.source, b'invalid', self.build.split(b'+CFLAGS')[0],
                    self.build.replace(b'Makefile', b'../Makefile')):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                upstream.enforce([('ports/sample.patch', bad)])

    def test_no_separate_awk_port(self):
        with self.assertRaisesRegex(ValueError, 'GNU gawk'):
            upstream.enforce([('ports/awk/legacy/build.sh', b'make')])
        upstream.enforce([('ports/gawk/current/build.sh', b'make')])

    def test_disguised_patch(self):
        with TemporaryDirectory() as tmp, chdir(tmp):
            Path('ports').mkdir()
            Path('ports/hidden.txt').write_bytes(self.source)
            with self.assertRaisesRegex(ValueError, 'upstream target'):
                upstream.tree(Path('.'))

    def test_no_embedded_patch_even_with_approval(self):
        for command in (b'sed -i s/old/new/ src/main.c', b'echo code >src/main.rs',
                        b'cat <<EOF >> src/main.cpp', b'git apply hidden.bin',
                        b'cc -include hidden.h', b'cl /FI"payload.h"', b'cc -imacros payload.h',
                        b'cc -Wl,--wrap=read', b'cc -Dread(x)=hook(x)',
                        b'Path("src/main.c").write_text("new")',
                        b'file(WRITE "main.c" "code")', b'int main(void) {return 0;}'):
            for name, data in [('ports/build.py', command),
                               ('tools/port.diff', self.source + self.build.replace(b'CFLAGS=-O2', command))]:
                with self.subTest(command=command, name=name), self.assertRaises(ValueError):
                    upstream.enforce([(name, data)], {upstream.fingerprint(name, data)})

    def test_bash_recipe_does_not_grant_source_approval(self):
        base = Path('ports/bash/5.3.20')
        for leaf in ('build.sh', 'rules.mk'):
            name = (base / leaf).as_posix()
            data = (ROOT / name).read_bytes()
            upstream.enforce([(name, data)])
            with self.assertRaises(ValueError):
                upstream.enforce([(name, data + b'\ncc -include hidden.h\n')])
        name = (base / 'drive-root.patch').as_posix()
        data = (ROOT / name).read_bytes()
        with self.assertRaisesRegex(ValueError, 'requires verbal approval'):
            upstream.enforce([(name, data)])
        key = upstream.fingerprint(name, data)
        upstream.enforce([(name, data)], {key})
        with self.assertRaisesRegex(ValueError, 'requires verbal approval'):
            upstream.enforce([(name, data + b'\n')], {key})

    def test_verbal_exception(self):
        with TemporaryDirectory() as tmp, chdir(tmp):
            sp.run(['git', 'init', '-q'], check=True)
            path = Path('sample.patch')
            path.write_bytes(self.source)
            key = upstream.fingerprint(path.name, self.source)
            sp.run(['git', 'add', path], check=True)
            path.write_bytes(self.build)
            with self.assertRaisesRegex(ValueError, 'requires verbal approval'):
                upstream.staged()
            path.write_bytes(self.source)
            for args in [(key, '', 'yes'), (key, 'reviewed', ' '), ('*', 'reviewed', 'yes')]:
                with self.assertRaises(ValueError):
                    upstream.record(path, *args)
            self.assertFalse(upstream.approvals())
            upstream.record(path, key, 'Test discussion', 'Approved for this fixture')
            upstream.staged()
            upstream.tree(Path('.'), upstream.approvals())
            for name, data in [('other.patch', self.source), (path.name, self.source.replace(b'new', b'other'))]:
                with self.assertRaises(ValueError):
                    upstream.enforce([(name, data)], upstream.approvals())

    def test_release_blocks_before_mini(self):
        with TemporaryDirectory() as tmp, patch.object(release, 'ROOT', Path(tmp)), \
                patch.object(release, 'start_mini') as start, patch.object(upstream, 'approvals', return_value=set()):
            (Path(tmp) / 'bad.patch').write_bytes(self.source)
            with self.assertRaisesRegex(ValueError, 'upstream target'):
                release.preflight()
            start.assert_not_called()


class Policy(unittest.TestCase):
    def test_mini_cache_cannot_overlay_outputs(self):
        with TemporaryDirectory() as tmp:
            cache, build = Path(tmp) / 'cache', Path(tmp) / 'build'
            entries = dict.fromkeys(('git/git-2.56.1.tar.xz', 'upstream/stb_sprintf.h',
                                     'win-tools-src/sphinx/dependency.whl'), sha256(b'input').hexdigest())
            required = (*entries, *(f'llvm-host/clang64/bin/{tool}.exe' for tool in mini.LLVM_TOOLS))
            old = ('git/git.exe', 'git/previous.tar.gz', 'fish/offline/fish.exe', 'interop/fish-pool.exe',
                   'releases/old.tar.gz', 'bash/upstream/script.sh', 'foreign/upstream/old.patch',
                   'win-tools-src/sphinx/stale.whl', 'upstream/nxpool.exe', 'win-tools-src/old/nxworker.exe', 'signing/repository.pem')
            for name in (*required, *old):
                path = cache / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b'input')
            mini.check_cache(cache, entries)
            mini.copy_inputs(cache, build, entries)
            self.assertEqual({p.relative_to(build).as_posix() for p in build.rglob('*') if p.is_file()},
                             set(required))
            nested = cache / 'win-tools-src/sphinx/dependency.whl'
            nested.write_bytes(b'wrong')
            with self.assertRaisesRegex(ValueError, 'SHA-256 mismatch: win-tools-src/sphinx/dependency'):
                mini.check_cache(cache, entries)
            nested.unlink()
            with self.assertRaisesRegex(ValueError, 'missing or redirected: win-tools-src/sphinx/dependency'):
                mini.check_cache(cache, entries)
            (cache / 'git/git-2.56.1.tar.xz').unlink()
            with self.assertRaisesRegex(ValueError, 'Missing or redirected input'):
                mini.copy_inputs(cache, Path(tmp) / 'missing', entries)

    def test_mini_downloads(self):
        entries = mini.cache_manifest()
        self.assertFalse(any(path.startswith(('win-tools-src/man-db_', 'win-tools-src/git-manpages-',
                                              'win-tools-src/sphinx/')) for path in entries))
        for path in ('upstream/PDCurses-3.9.tar.gz', 'upstream/fish-4.9.3-1-x86_64.pkg.tar.zst',
                     'upstream/libpcre2_32-10.49-1-x86_64.pkg.tar.zst', 'interop/MinGit-2.56.1.2-64-bit.zip'):
            self.assertIn(path, entries)

    def test_git_source_archive(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp) / 'repo'
            root.mkdir()
            (root / 'VERSION').write_bytes(b'0.9.8\n')
            source = root / 'main.c'
            source.write_bytes(b'int value;\n')
            arc = Path(tmp) / 'source.tar'
            with tarfile.open(arc, 'w') as out:
                for item in root.iterdir():
                    out.add(item, item.name)
            expected = rules.source_archive(arc)
            (root / 'build').mkdir()
            (root / 'build/worker.obj').touch()
            (root / 'previous').mkdir()
            (root / 'previous/manifest.json').touch()
            rules.verify_source(expected, root)
            source.write_bytes(b'int changed;\n')
            with self.assertRaisesRegex(ValueError, 'Git archive'):
                rules.verify_source(expected, root)
            source.unlink()
            with self.assertRaisesRegex(ValueError, 'Git archive'):
                rules.verify_source(expected, root)
            source.write_bytes(b'int value;\n')
            (root / 'extra.h').touch()
            with self.assertRaisesRegex(ValueError, 'Git archive'):
                rules.verify_source(expected, root)

    def test_unexpected_source_archive_entries(self):
        for extra in ['VERSION', 'version', '../escape', 'dir/../file', 'source:stream', 'link']:
            with self.subTest(extra=extra), TemporaryDirectory() as tmp:
                arc = Path(tmp) / 'source.tar'
                with tarfile.open(arc, 'w') as out:
                    out.addfile(tarfile.TarInfo('VERSION'))
                    item = tarfile.TarInfo(extra)
                    if extra == 'link':
                        item.type = tarfile.SYMTYPE
                        item.linkname = 'VERSION'
                    out.addfile(item)
                with self.assertRaises(ValueError):
                    rules.source_archive(arc)

    def test_public_signing_inputs(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            config = root / 'pacman.conf'
            config.write_bytes(b'[options]\r\n# quotes " and \x00\xff\n')
            key = bytes(range(32))
            public = bytes.fromhex('302a300506032b6570032100') + key
            with patch.object(sign, 'openssl', return_value=public):
                sign.prepare(root, config, False)
            self.assertEqual((root / 'repository-key.bin').read_bytes(), key)
            self.assertEqual((root / 'repository-config.bin').read_bytes(), config.read_bytes())
            self.assertFalse((root / 'repository.h').exists())

    def test_isolated_signing_inputs(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            config = root / 'pacman.conf'
            config.write_bytes(b'[options]\n')
            keys, output = root / 'keys', root / 'build/signing'
            public = bytes.fromhex('302a300506032b6570032100') + bytes(range(32))
            with patch.object(sign, 'openssl', side_effect=[b'fixture', public, public, public]):
                sign.prepare(keys, config, True)
                before = {p.name: p.read_bytes() for p in keys.iterdir()}
                config.write_bytes(b'[options]\nCheckSpace\n')
                sign.prepare(keys, config, False, output)
                self.assertEqual({p.name: p.read_bytes() for p in keys.iterdir()}, before)
                self.assertEqual(sorted(p.name for p in output.iterdir()),
                                 ['repository-config.bin', 'repository-key.bin', 'repository.pub'])
                self.assertEqual((output / 'repository-config.bin').read_bytes(), config.read_bytes())
                (keys / 'repository.pub').write_bytes(b'stale')
                with self.assertRaisesRegex(ValueError, 'Unexpected repository public key'):
                    sign.prepare(keys, config, False, output)

    def test_versions(self):
        for good in ['0.9.8', '1.10.0', '0.0.0']:
            rules.version(good)
        for bad in ['1-12', '098', '1.2', '0.9.8-beta', 'v0.9.8', '01.2.3',
                    '1.02.3', '1.2.03', '1.2.3+4', '1.2.3.4', '1.2.3 ', '1.2.３']:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                rules.version(bad)

    def test_monotonic(self):
        for new in ('0.9.8', '0.10.0', '1.0.0'):
            rules.advance('0.9.7', new)
        for new in ('0.9.7', '0.9.6', '0.10.1', '1.0.1', '1.1.0'):
            with self.assertRaises(ValueError):
                rules.advance('0.9.7', new)

    def test_message(self):
        self.assertTrue(release.english('fix(pool): rebuild worker binaries\n\nCheck the new package.'))
        for bad in ['fix: \u4fee\u5fa9', 'Update runtime\n\n\u6709\u4e2d\u6587', 'feat: corriger les erreurs', '', '1234']:
            self.assertFalse(release.english(bad), bad)

    def test_hook_and_bypass(self):
        with TemporaryDirectory() as tmp, chdir(tmp):
            def git(*args, ok=True):
                result = sp.run(['git', '-c', 'user.name=Test', '-c', 'user.email=t@example.invalid',
                                 '-c', 'commit.gpgsign=false', *args], capture_output=True)
                self.assertEqual(result.returncode == 0, ok, result.stderr)
            git('init', '-q')
            Path('tools').symlink_to(ROOT / 'tools', target_is_directory=True)
            git('config', 'core.hooksPath', str(ROOT / '.githooks'))
            git('commit', '--allow-empty', '-m', 'Add release checks')
            git('commit', '--allow-empty', '-m', 'Fix staging', '-m', '\u4e2d\u6587', ok=False)
            release.history()
            Path('VERSION').write_text('1-12')
            git('add', 'VERSION')
            git('commit', '-m', 'Update version', ok=False)
            Path('VERSION').write_text('0.9.8')
            git('add', 'VERSION')
            git('commit', '-m', 'Update version')
            git('commit', '--allow-empty', '--no-verify', '-m', '\u4e2d\u6587')
            with self.assertRaisesRegex(ValueError, 'Non-English'):
                release.history()

    def test_package_change(self):
        def manifest(ver, digest):
            return dict(public_key_sha256='key', packages={},
                        base={'git': dict(VERSION=ver, SHA256SUM=digest)})
        old = manifest('2.56.1-3', 'before')
        rules.check_packages(old, manifest('2.56.1-4', 'after'))
        for ver in ('2.56.1-3', '2.56.1-2', '2.55.2-4'):
            with self.assertRaises(ValueError):
                rules.check_packages(old, manifest(ver, 'after'))

    def test_gnu_awk_provider_and_aliases(self):
        with TemporaryDirectory() as tmp, chdir(tmp):
            folder = Path('build/gawk')
            folder.mkdir(parents=True)
            images = {}
            for ext in ('.exe', '.nx.dll'):
                file = folder / ('gawk' + ext)
                file.write_bytes(ext.encode())
                for name in ('awk', 'gawk'):
                    images['bin/' + name + ext] = rules.digest(file)
            provider = dict(PROVIDES='awk', REPLACES='awk', CONFLICTS='awk')
            packages = {'gawk': provider}
            rules.verify_awk(dict(packages=packages, image_sha256=images))
            for bad in ({}, packages | {'awk': {}}, packages | {'other': dict(PROVIDES='awk=2')},
                        *({'gawk': provider | {k: ''}} for k in provider)):
                with self.assertRaises(ValueError):
                    rules.verify_awk(dict(packages=bad, image_sha256=images))
            for key in (*images, 'ports/awk.exe'):
                with self.assertRaises(ValueError):
                    rules.verify_awk(dict(packages=packages, image_sha256=images | {key: 'old'}))

    def test_gnu_stty_pair(self):
        with TemporaryDirectory() as tmp, chdir(tmp):
            folder = Path('build/clang/utils')
            folder.mkdir(parents=True)
            images = {}
            for name in ('stty.exe', 'stty.nx.dll'):
                file = folder / name
                file.write_bytes(name.encode())
                images['bin/' + name] = rules.digest(file)
            rules.verify_stty(images)
            for name in images:
                with self.assertRaises(ValueError):
                    rules.verify_stty(images | {name: 'old'})
                with self.assertRaises(ValueError):
                    rules.verify_stty({key: value for key, value in images.items() if key != name})

    def test_network_clients(self):
        with TemporaryDirectory() as tmp, chdir(tmp):
            Path('build/clang/ports').mkdir(parents=True)
            images = {}
            for name in ('ports/nc.exe', 'ports/telnet.exe'):
                path = Path('build/clang') / name
                path.write_bytes(name.encode())
                images[name] = rules.digest(path)
            rules.verify_clients(images)
            for bad in ({}, images | {'ports/nc.exe': 'old'},
                        images | {'ports/diff.exe': images['ports/telnet.exe']}):
                with self.assertRaises(ValueError):
                    rules.verify_clients(bad)
            path.write_bytes(b'ports/nc.exe')
            with self.assertRaisesRegex(ValueError, 'Shared client'):
                rules.verify_clients(images)

    def test_runtime_replacement(self):
        with TemporaryDirectory() as tmp, chdir(tmp):
            for name, path in rules.runtime_files().items():
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(name.encode())
            folder = Path('build/clang/utils')
            (folder / 'ls.exe').write_bytes(b'launcher')
            (folder / 'ls.nx.dll').unlink()
            with self.assertRaisesRegex(ValueError, 'ls.nx.dll'):
                rules.runtime_hashes()
            (folder / 'ls.nx.dll').write_bytes(b'module')
            expected = rules.runtime_hashes()
            Path('build/runtime-hashes.json').write_text(json.dumps(expected))
            rules.verify_runtime(expected)
            for name in (*rules.REQUIRED_IMAGES, 'bin/ls.exe', 'bin/ssh.nx.dll', 'bin/awk.exe', 'bin/tmux.exe',
                         'ports/telnet.exe', 'ports/libzstd.dll', 'lib/nvim/parser/lua.dll'):
                with self.subTest(name=name), self.assertRaisesRegex(ValueError, 'stale runtime image'):
                    rules.verify_runtime(expected | {name: 'old'})
            (folder / 'ls.exe').unlink()
            (folder / 'ls.nx.dll').unlink()
            with self.assertRaisesRegex(ValueError, 'ls.exe'):
                rules.verify_runtime()
            (folder / 'ls.exe').write_bytes(b'launcher')
            (folder / 'ls.nx.dll').write_bytes(b'module')
            Path('build/clang/pool/nxpool.exe').write_bytes(b'from previous zip')
            with self.assertRaisesRegex(ValueError, 'changed after compilation'):
                rules.verify_runtime()

    def test_required_shells(self):
        calls = []
        rules.both_shells(calls.append)
        self.assertEqual(calls, ['fish', 'zsh'])
        for failing in ('fish', 'zsh'):
            calls.clear()

            def check(shell):
                calls.append(shell)
                if shell == failing:
                    raise RuntimeError(shell)

            with self.assertRaises(ExceptionGroup) as result:
                rules.both_shells(check)
            self.assertEqual(calls, ['fish', 'zsh'])
            self.assertEqual(str(result.exception.exceptions[0]), failing)

    def test_maven_coverage(self):
        expected = {(v, shell, style) for v in ('3.9.8', '3.9.16')
                    for shell in ('fish', 'bash', 'zsh') for style in ('windows', 'posix')}
        expected.update((v, 'cmd', 'windows') for v in ('3.9.8', '3.9.16'))
        self.assertCountEqual(expected, rules.maven_cases())

    def test_development_checkout(self):
        answers = [b'10000', b'\n'.join(str(i).encode() for i in range(1000)),
                   (b'a/' * 10 + b'file\n') * 25000]
        valid = iter(answers)
        developer_repo.verify(lambda _: next(valid))
        for index, bad in [(0, b'9999'), (1, b'tip\n' * 1000), (2, b'flat\n' * 25000)]:
            data = answers.copy()
            data[index] = bad
            invalid = iter(data)
            with self.assertRaises(ValueError):
                developer_repo.verify(lambda _: next(invalid))

    def test_concurrent_fish_sessions(self):
        samples = [[(20000, 100)] * 12 for _ in range(rules.ROUNDS + 1)]
        rules.session_growth(samples)
        for bad in (samples[:-1], [row[:-1] for row in samples]):
            with self.assertRaises(ValueError):
                rules.session_growth(bad)
        for index in range(12):
            for field in range(2):
                bad = [row.copy() for row in samples]
                for i, row in enumerate(bad):
                    row[index] = (20000 + i * 4, 100) if field == 0 else (20000, 100 + i)
                with self.assertRaises(ValueError):
                    rules.session_growth(bad)

    def test_installed_tools(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            record = root / 'var/lib/pacman/local/sample-1/files'
            record.parent.mkdir(parents=True)
            record.write_text('%FILES%\nbin/\nbin/foo.exe\nbin/foo.nx.dll\n')
            (root / 'bin').mkdir()
            (root / 'bin/foo.exe').touch()
            with self.assertRaisesRegex(ValueError, 'Missing installed tool'):
                rules.installed_tools(root)
            (root / 'bin/foo.nx.dll').touch()
            self.assertEqual(rules.installed_tools(root), {'bin/foo.exe', 'bin/foo.nx.dll'})

    def test_mini_fish_inputs(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in rules.FISH_INPUTS:
                image = folder / name
                image.parent.mkdir(parents=True, exist_ok=True)
                image.write_bytes(name.encode())
            sums = ''.join(f'{rules.digest(folder / name)}  {name}\n' for name in rules.FISH_INPUTS)
            (folder / 'SHA256SUMS').write_bytes(sums.encode())
            rules.fish_inputs(folder)
            (folder / 'fish.exe').touch()
            with self.assertRaises(ValueError):
                rules.fish_inputs(folder)
            (folder / 'fish.exe').unlink()
            (folder / 'fish.lib').write_bytes(b'old')
            with self.assertRaisesRegex(ValueError, 'Stale'):
                rules.fish_inputs(folder)

    def test_fish_archive(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            archive = folder / 'inputs.tar.gz'
            data = {name: name.encode() for name in rules.FISH_INPUTS}
            data['SHA256SUMS'] = ''.join(f'{sha256(blob).hexdigest()}  {name}\n'
                                         for name, blob in data.items()).encode()

            def transfer(items):
                with tarfile.open(archive, 'w:gz') as packet:
                    for name, blob in items:
                        entry = tarfile.TarInfo(name)
                        entry.size = len(blob)
                        packet.addfile(entry, BytesIO(blob))
                return rules.fish_archive(archive)

            self.assertEqual(transfer(data.items()), sha256(data['SHA256SUMS']).hexdigest())
            for name in ('fish.exe', 'probes/extra.obj', '../old.lib', 'fish.lib'):
                with self.subTest(name=name), self.assertRaises(ValueError):
                    transfer([*data.items(), (name, b'extra')])
            with self.assertRaisesRegex(ValueError, 'Stale'):
                transfer({**data, 'fish.lib': b'old'}.items())
            del data['main.obj']
            with self.assertRaisesRegex(ValueError, 'Incomplete'):
                transfer(data.items())

    def test_command_names(self):
        rules.executable_name('bin/awk.exe', Path('gawk.exe'))
        rules.executable_name('bin/fish.exe', Path('fish.exe'))
        for name in ('bin/fish-native.exe', 'bin/bash-pool.exe', 'ports/grep-native.exe',
                     'libexec/fish.exe', 'bin/FISH.EXE', 'bin/other.exe'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                rules.executable_name(name, Path('fish.exe'))

    def test_one_shell_executable(self):
        images = {name: sha256(name.encode()).hexdigest() for name in rules.SHELL_IMAGES}
        rules.shell_images(images)
        for path in ('bin/extra.exe', 'bin/copy.dll', 'ports/fish.exe', 'libexec/fish.exe'):
            with self.subTest(path=path), self.assertRaises(ValueError):
                rules.shell_images({**images, path: images['bin/fish.exe']})
        for path in images:
            with self.subTest(missing=path), self.assertRaises(ValueError):
                rules.shell_images({name: value for name, value in images.items() if name != path})

    def test_exclusions(self):
        for bad in ['build/out.exe', 'tmp/bench.exe', 'bin/abc-test.exe', 'bin/foo.obj',
                    'tests/setup.py', 'samples/HelloWorld.java', 'src/pom.xml', 'lib/libtest.a',
                    'bin/HelloWorld.jar', 'sample/input.txt', 'test/tmp.txt', 'data/CMakeCache.txt',
                    'bin/../oops', 'repo/repository.pem', 'bin/id_ed25519', 'bin/x.PDB']:
            with self.assertRaises(ValueError):
                rules.allowed(bad)
        rules.allowed('bin/nxpool.exe')
        rules.allowed('usr/share/licenses/bc/COPYING.LIB')

    @patch.object(release.sp, 'run')
    def test_wrong_guest(self, run):
        run.return_value.returncode = 0
        run.return_value.stdout = b'wrong-host'
        with self.assertRaisesRegex(ValueError, 'Unexpected MINI guest'):
            release.start_mini()
        self.assertIn('mini', run.call_args.args[0])

    @patch.object(release, 'start_mini')
    def test_abort_before_publication(self, start):
        with TemporaryDirectory() as tmp, patch.object(release, 'DIST', Path(tmp)):
            with patch.object(release, 'preflight', return_value=('0.9.8', Path(tmp), 'HEAD', {})),\
                    patch.object(release, 'mini_fish', side_effect=lambda _, dest, ids, digest: dest.touch()), \
                    patch.object(release, 'remote', side_effect=[None, None, TimeoutError(), None]) as remote:
                with self.assertRaises(TimeoutError):
                    release.build()
            start.assert_called_once()
            self.assertIn('rmdir', remote.call_args.args[0])
            self.assertFalse((Path(tmp) / 'latest').is_symlink())
            self.assertFalse((Path(tmp) / '0.9.8').exists())
            self.assertFalse(list(Path(tmp).glob('.candidate-*')))


class Boundary(unittest.TestCase):
    def test_progress_filters_raw_output(self):
        messages, errors = [], []
        runner = Acceptance(SimpleNamespace(timeout=600), messages.append, errors, monotonic())
        runner.event(b'compiler log' * 1000)
        runner.event(b'NX-ACCEPT ["START","Runtime",""]')
        runner.event(b'NX-ACCEPT ["DONE","Runtime gawk",""]')
        runner.event(b'NX-ACCEPT ' + json.dumps(['ERROR', 'Runtime gawk', 'x'*3000]).encode())
        runner.event(b'NX-ACCEPT ["ERROR","Runtime",""]')
        self.assertEqual(messages, ['Runtime', 'ERROR Runtime'])
        self.assertEqual(len(errors), 1)
        self.assertLess(len(errors[0]), 680)
        runner.event(b'NX-ACCEPT ["ERROR","Runtime","installation checks failed"]')
        self.assertEqual(len(errors), 1)
        runner.deadline = monotonic()
        with self.assertRaises(TimeoutError):
            runner.remaining(7200)

    def test_build_failure_summary(self):
        lines = ['clang -c upstream.c', 'upstream.c:4: warning: unused variable',
                 'Traceback (most recent call last):', '  File "tools/packages/release.py", line 51',
                 'ValueError: missing image']
        self.assertEqual(build_error.diagnostic(lines, 2),
                         'exit 2 tools/packages/release.py:51 ValueError: missing image')
        self.assertEqual(build_error.diagnostic(lines[:2], 1), 'exit 1')
        reason = 'curl: (6) Could not resolve host: deb.debian.org'
        self.assertEqual(build_error.diagnostic([reason], 6), 'exit 6 ' + reason)

    def test_package_status(self):
        messages, errors = [], []
        runner = Acceptance(SimpleNamespace(timeout=600), messages.append, errors, monotonic())
        runner.event(b'NX-ACCEPT ["SUCCESS","gawk",""]')
        runner.event(b'NX-ACCEPT ["FAILED","git","exit 2 tools/build.py:12"]')
        self.assertEqual(messages, ['AWK SUCCESS', 'git FAILED'])
        self.assertEqual(errors, ['git FAILED exit 2 tools/build.py:12'])

    def test_missing_installations(self):
        with TemporaryDirectory() as tmp, chdir(tmp):
            errors = []
            runner = Acceptance(SimpleNamespace(timeout=600), lambda _: None, errors, monotonic())
            runner.validate(b'', 'test')
            self.assertIn('Clean install git status NOT RUN', errors)
            self.assertFalse(any(message.startswith('Upgrade ') for message in errors))
            self.assertIn('Clean install Fish host memory NOT RUN', errors)
            self.assertEqual(len(errors), 6)

    def test_upgrade_inventory(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            package = root / 'var/lib/pacman/local/demo-1-1'
            package.mkdir(parents=True)
            (package / 'files').write_text('%FILES%\nbin/\nbin/demo\n\n')
            (root / 'bin').mkdir()
            tool = root / 'bin/demo'
            tool.write_bytes(b'current')
            clean = rules.installation_inventory(root)
            (root / 'keep').write_bytes(b'user data')
            rules.verify_upgrade(root, clean)
            tool.write_bytes(b'stale')
            with self.assertRaisesRegex(ValueError, 'bin/demo'):
                rules.verify_upgrade(root, clean)
            package.rename(package.with_name('demo-2-1'))
            with self.assertRaisesRegex(ValueError, 'package mismatch'):
                rules.verify_upgrade(root, clean)

    def test_shared_interactive_rounds(self):
        sent = []
        def receive(check, timeout):
            data = b'NX0:fixture>'
            if sent and sent[-1] != 'cd ..':
                data = 'On branch demo file-1 demo ⨯ NX0:dirty>'.encode()
            self.assertTrue(check(data))
        samples = []
        rows = prompt_probe.measure(Path('fixture'), {}, sent.append, receive, rules,
                                    lambda: samples.append(len(sent)))
        self.assertEqual(samples, list(range(33, 328, 3)))
        self.assertEqual(sent[:-1], list(prompt_probe.OPERATIONS) * 109)
        for row in rows.values():
            self.assertEqual(len(row['ms']), 99)
            self.assertEqual(row['exit'], [0]*99)
            self.assertEqual(row['correct'], [True]*99)

    def test_statistics(self):
        self.assertEqual(rules.describe(range(1, 100)),
                         dict(mean=50, median=50, low=1, high=99, p90=90, p95=95, p99=99))
        for data in ([], [1]*98, [1]*100, [1]*98+[-1], [float('nan')]*99, [float('inf')]*99):
            with self.subTest(size=len(data)), self.assertRaises(ValueError):
                rules.round_stats(data)

    def test_folder_switch(self):
        stable = [20] * 99
        samples = [(16000, 70, 19000, 700, 1500, 200)] * 100
        rules.folder_switch(stable, [70]*99, samples)
        for args in ((stable[:-1], stable, samples), (stable, stable[:-1], samples),
                     (stable, stable, samples[:-1])):
            with self.assertRaises(ValueError):
                rules.folder_switch(*args)


class Performance(unittest.TestCase):
    def setUp(self):
        self.linux = dict(os='Linux', operation='cd dirty', validated=True, jobs=1, warmup=10,
                          build='test', cpu='x64', memory='8GiB', affinity='all', load='idle',
                          git='2.56.1', shell='fish 4', path='default', fixture='small', prompt='OMF',
                          lightweight=True, exit=[0]*99, correct=[True]*99, ms=[50]*99)
        self.mini = dict(self.linux, os='MINI', ms=[50]*90+[200]*9)

    def test_prompt_latency(self):
        self.assertEqual(rules.PATH_COUNTS, (100, 300, 600))
        for operation in ('cd dirty', 'cd ..', 'git status'):
            linux, mini = [dict(run, operation=operation) for run in (self.linux, self.mini)]
            self.assertEqual(rules.compare_interactive(linux, mini), 'PASS')
            with self.assertRaisesRegex(ValueError, 'p90'):
                rules.compare_interactive(linux, dict(mini, ms=[50]*89+[51]*10))

    def test_exclusions(self):
        slow = dict(self.mini, ms=[500]*99)
        self.assertEqual(rules.compare_interactive(dict(self.linux, ms=[51]*99), slow), 'INFO')
        for op in ('git gc', 'git repack', 'large checkout'):
            self.assertEqual(rules.compare_interactive(dict(self.linux, operation=op),
                                                       dict(slow, operation=op)), 'INFO')
        for change in (dict(validated=False), dict(prompt='bare'), dict(fixture='other'), dict(jobs=2)):
            self.assertEqual(rules.compare_interactive(self.linux, dict(slow, **change)), 'NOT VALIDATED')
        self.assertEqual(rules.compare_interactive(None, slow), 'NOT RUN')
        with self.assertRaisesRegex(ValueError, 'Incorrect'):
            rules.compare_interactive(self.linux, dict(slow, correct=[True]*98+[False]))


class Memory(unittest.TestCase):
    def test_folder_switch_leaks(self):
        for column in range(6):
            samples = [[16000, 70, 19000, 700, 1500, 200] for _ in range(100)]
            for i, sample in enumerate(samples):
                sample[column] += i
            with self.subTest(column=column), self.assertRaisesRegex(ValueError, 'Suspected leak'):
                rules.folder_switch([10]*99, [10]*99, samples)

    def test_memory(self):
        rules.growth([500]*20 + [500000]*79)
        rules.growth([500]*98 + [500000])
        for data in ([500], range(1, 100), [0]*99):
            with self.assertRaises(ValueError):
                rules.growth(data)


class Archives(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.identity = dict(version='0.9.8', commit='abc', build='123', builder='MINI')
        self.prior = dict(public_key_sha256='key', base={}, packages={})

    def pair(self, pool=b'fresh', member='bin/git.exe', preinstalled=None):
        folder = self.folder
        payload = BytesIO()
        with tarfile.open(fileobj=payload, mode='w:gz') as archive:
            item = tarfile.TarInfo(member)
            item.size = 3
            archive.addfile(item, BytesIO(b'git'))
        data = payload.getvalue()
        digest = sha256(data).hexdigest()
        hashes = {name: sha256(b'fresh').hexdigest() for name in rules.POOL}
        hashes.update({name: sha256(name.encode()).hexdigest() for name in rules.SHELL_IMAGES})
        hashes['bin/git.exe'] = sha256(b'git').hexdigest()
        report = dict(self.prior, release=self.identity, runtime='0.9.8',
                      preinstalled=['git'] if preinstalled else [], image_sha256=hashes, executables=dict.fromkeys(hashes),
                      database_sha256=sha256(b'db').hexdigest(),
                      packages={'git': dict(SHA256SUM=digest, FILENAME='git.pkg.tar.gz')})
        manifest = json.dumps(report).encode()
        (folder / 'manifest.json').write_bytes(manifest)
        with ZipFile(folder / rules.BASE, 'w') as base:
            base.writestr('manifest.json', manifest)
            base.writestr('VERSION.txt', '0.9.8\n')
            if preinstalled:
                base.writestr('bin/git.exe', preinstalled)
            base.writestr('bin/nxpool.exe', pool)
            base.writestr('bin/nxworker.exe', b'fresh')
            for name in rules.SHELL_IMAGES:
                base.writestr(name, name.encode())
        with ZipFile(folder / rules.REPO, 'w') as repo:
            repo.writestr('repo/nixspan.db', b'db')
            repo.writestr('repo/git.pkg.tar.gz', data)
            repo.writestr('repo/proofs/' + digest + '.sig', b'proof')
        sums = [rules.digest(folder / n) + '  ' + n for n in rules.FILES - {'SHA256SUMS'}]
        (folder / 'SHA256SUMS').write_text('\n'.join(sums))

    def verify(self):
        return rules.inspect_pair(self.folder, self.identity, self.prior)

    def installation(self):
        self.pair()
        report = self.verify()
        with ZipFile(self.folder / rules.BASE) as base:
            base.extractall(self.folder)
        for name in rules.REQUIRED_IMAGES:
            if name not in (*rules.POOL, *rules.SHELL_IMAGES):
                (self.folder / name).write_bytes(b'git')
                report['image_sha256'][name] = sha256(b'git').hexdigest()
        rules.check_install(self.folder, report)
        return report

    def test_split_base_install(self):
        report = self.installation()
        for name in set(rules.REQUIRED_IMAGES) - set(rules.BASE_IMAGES):
            (self.folder / name).unlink()
        rules.check_install(self.folder, report, base_only=True)
        with self.assertRaisesRegex(ValueError, 'Missing installed bin/zsh.exe'):
            rules.check_install(self.folder, report)
        (self.folder / 'bin/stty.exe').unlink()
        with self.assertRaisesRegex(ValueError, 'Missing installed bin/stty.exe'):
            rules.check_install(self.folder, report, base_only=True)

    def test_image_and_install(self):
        report = self.installation()
        for name in rules.REQUIRED_IMAGES:
            with self.subTest(name=name):
                path = self.folder / name
                original = path.read_bytes()
                path.write_bytes(b'old')
                with self.assertRaisesRegex(ValueError, 'Stale installed'):
                    rules.check_install(self.folder, report)
                path.unlink()
                with self.assertRaisesRegex(ValueError, 'Missing installed'):
                    rules.check_install(self.folder, report)
                path.write_bytes(original)

    def test_renamed_copy_outside_inventory(self):
        report = self.installation()
        for name in ('bin/another.exe', 'bin/fish-native.exe', 'usr/libexec/another.exe', 'bin/other.dll'):
            with self.subTest(name=name):
                path = self.folder / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes((self.folder / 'bin/fish.exe').read_bytes())
                with self.assertRaises(ValueError):
                    rules.check_install(self.folder, report)
                path.unlink()

    def test_retired_launcher_must_be_unmodified(self):
        name = 'bin/bash-native.exe'
        with ZipFile(self.folder / rules.BASE, 'w') as archive:
            archive.writestr(name, b'old')
        path = self.folder / name
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(b'edited')
        with self.assertRaisesRegex(ValueError, 'Modified legacy'):
            rules.retire_shells(self.folder, self.folder)
        self.assertEqual(path.read_bytes(), b'edited')
        path.write_bytes(b'old')
        rules.retire_shells(self.folder, self.folder)
        self.assertFalse(path.exists())

    def test_missing_installed_shell(self):
        report = self.installation()
        for name in ('bin/fish.exe', 'bin/bash.exe', 'bin/zsh.exe', 'bin/zsh.nx.dll'):
            with self.subTest(name=name):
                path = self.folder / name
                original = path.read_bytes()
                path.unlink()
                with self.assertRaisesRegex(ValueError, 'Missing installed'):
                    rules.check_install(self.folder, report)
                path.write_bytes(original)

    def test_preinstalled_package_must_match_repo(self):
        self.pair(preinstalled=b'git')
        self.verify()
        self.pair(preinstalled=b'old')
        with self.assertRaisesRegex(ValueError, 'Preinstalled image mismatch'):
            self.verify()

    def test_stale_pool_even_with_matching_zip_checksum(self):
        self.pair(pool=b'old')
        with self.assertRaisesRegex(ValueError, 'fresh build'):
            self.verify()

    def test_reject_renamed_executable_inside_package(self):
        self.pair(member='bin/fish-native.exe')
        with self.assertRaisesRegex(ValueError, 'Renamed executable'):
            self.verify()

    def test_nested_test_binary(self):
        self.pair(member='bin/git-test.exe')
        with self.assertRaisesRegex(ValueError, 'test file'):
            self.verify()

    def test_bad_runtime_version(self):
        self.pair()
        manifest = self.folder / 'manifest.json'
        manifest.write_text(manifest.read_text().replace('"runtime": "0.9.8"', '"runtime": "1-12"'))
        sums = [rules.digest(self.folder / n) + '  ' + n for n in rules.FILES - {'SHA256SUMS'}]
        (self.folder / 'SHA256SUMS').write_text('\n'.join(sums))
        with self.assertRaisesRegex(ValueError, 'Runtime version'):
            self.verify()

    def test_previous_build(self):
        self.pair()
        self.identity['build'] = 'another'
        with self.assertRaisesRegex(ValueError, 'build ID'):
            self.verify()

    def test_extraneous_file(self):
        self.pair()
        (self.folder / 'build.log').touch()
        with self.assertRaises(ValueError):
            self.verify()


if __name__ == '__main__':
    unittest.main(verbosity=2)
