"""Run on the release controller without a VM or build cache."""
from contextlib import chdir
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import subprocess as sp
import sys
import tarfile
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import release
sys.path.insert(0, str(ROOT / "tests/lifecycle"))
import developer_repo
from packages import rules, upstream


class Upstream(unittest.TestCase):
    source = b'--- a/src/main.c\n+++ b/src/main.c\n@@ -1 +1 @@\n-old\n+new\n'
    build = b'--- a/Makefile\n+++ b/Makefile\n@@ -1 +1 @@\n-CFLAGS=-O1\n+CFLAGS=-O2\n'

    def test_build_only(self):
        upstream.enforce([('ports/sample.patch', self.build),
                          ('ports/build.sh', b'cc src/main.c -o tool\n')])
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

    def test_pool_replacement(self):
        with TemporaryDirectory() as tmp, chdir(tmp):
            pool = Path('build/clang/pool')
            pool.mkdir(parents=True)
            for name in rules.POOL:
                (pool / Path(name).name).write_bytes(b'compiled')
            Path('build/pool-hashes.json').write_text(json.dumps(rules.pool_hashes()))
            rules.verify_pool()
            (pool / 'nxpool.exe').write_bytes(b'from previous zip')
            with self.assertRaisesRegex(ValueError, 'changed after compilation'):
                rules.verify_pool()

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

    def test_latency(self):
        rules.latency([49.999]*30, 30)
        for data in ([], [1]*29, [1]*29+[50], [float('nan')]*30):
            with self.assertRaises(ValueError):
                rules.latency(data, 30)

    def test_prompt_latency(self):
        self.assertEqual(rules.PATH_COUNTS, (100, 300, 600))
        for shell in ('fish', 'zsh'):
            rules.prompt_latency(shell, [1]*30, [1]*30, [1]*180)
            for column in range(3):
                with self.subTest(shell=shell, column=column):
                    samples = [[1]*30, [1]*30, [1]*180]
                    samples[column][-1] = 50
                    with self.assertRaises(ExceptionGroup):
                        rules.prompt_latency(shell, *samples)
                    samples[column].pop()
                    with self.assertRaises(ExceptionGroup):
                        rules.prompt_latency(shell, *samples)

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
        samples = [[(20000, 100)] * 12 for _ in range(21)]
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

    def test_folder_switch_speed_and_completion(self):
        stable = [20] * 100
        samples = [(16000, 70, 19000, 700, 1500, 200)] * 101
        rules.folder_switch(stable, stable, samples)
        for bad in (stable[:-1], stable[:-1] + [50], stable[:80] + [23] * 20):
            with self.assertRaises(ValueError):
                rules.folder_switch(bad, stable, samples)
            with self.assertRaises(ValueError):
                rules.folder_switch(stable, bad, samples)
        with self.assertRaises(ValueError):
            rules.folder_switch(stable, stable, samples[:-1])

    def test_folder_switch_leaks(self):
        for column in range(6):
            for growth in ([i for i in range(101)], [0]*80 + [2048]*21):
                samples = [[16000, 70, 19000, 700, 1500, 200] for _ in range(101)]
                for sample, extra in zip(samples, growth):
                    sample[column] += extra
                with self.subTest(column=column), self.assertRaises(ValueError):
                    rules.folder_switch([10]*100, [10]*100, samples)

    def test_memory(self):
        rules.growth([500, 501, 502], 5)
        for data in ([500], [500, 501, 5621]):
            with self.assertRaises(ValueError):
                rules.growth(data, 5)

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
            with patch.object(release, 'preflight', return_value=('0.9.8', Path(tmp), 'HEAD')),\
                    patch.object(release, 'remote', side_effect=[None, None, TimeoutError(), None]) as remote:
                with self.assertRaises(TimeoutError):
                    release.build()
            start.assert_called_once()
            self.assertIn('rmdir', remote.call_args.args[0])
            self.assertFalse((Path(tmp) / 'latest').is_symlink())
            self.assertFalse((Path(tmp) / '0.9.8').exists())
            self.assertFalse(list(Path(tmp).glob('.candidate-*')))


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
            if name not in rules.POOL:
                (self.folder / name).write_bytes(b'git')
                report['image_sha256'][name] = sha256(b'git').hexdigest()
        rules.check_install(self.folder, report)
        return report

    def test_image_and_install(self):
        report = self.installation()
        for name in rules.REQUIRED_IMAGES:
            with self.subTest(name=name):
                path = self.folder / name
                original = path.read_bytes()
                path.write_bytes(b'old')
                with self.assertRaisesRegex(ValueError, 'Stale installed'):
                    rules.check_install(self.folder, report)
                path.write_bytes(original)

    def test_missing_installed_shell(self):
        report = self.installation()
        for name in ('bin/fish.exe', 'bin/bash.exe', 'bin/zsh.exe', 'bin/zsh.nx.dll'):
            with self.subTest(name=name):
                path = self.folder / name
                path.unlink()
                with self.assertRaisesRegex(ValueError, 'Missing installed'):
                    rules.check_install(self.folder, report)
                path.write_bytes(b'git')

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
