"""Build a disposable development checkout using real Git commits and local branches."""
from pathlib import Path

COMMITS = 10_000
BRANCHES = 1_000
TRACKED = 25_000
DEPTH = 10


def module(i):
    return Path('src', f'module-{i % 100:02}', 'packages', f'pkg-{i % 17:02}',
                'lib', 'components', 'core', 'internal', 'services', 'models')


def history(stream):
    # Import before adding the large checkout so small edits never rewrite a giant flat tree.
    for i in range(1, COMMITS):
        stream.write(f'commit refs/heads/demo\nmark :{i}\n'
                     f'committer Developer <dev@example.invalid> {1600000000 + i * 600} +0000\n'
                     f'data <<END\nUpdate module revision {i}\nEND\n'
                     f'M 100644 inline history/module-{i % 100:02}.txt\ndata <<END\n{i}\nEND\n\n')
    for i in range(1, BRANCHES):
        stream.write(f'reset refs/heads/feature/task-{i:04}\nfrom :{i * COMMITS // BRANCHES}\n\n')
    stream.write('done\n')


def populate(repo, command):
    repo.mkdir()
    command('init -q -b demo')
    batch = repo.parent / 'history.input'
    try:
        with batch.open('w', encoding='ascii', newline='\n') as stream:
            history(stream)
        command('fast-import --quiet < ../history.input')
    finally:
        batch.unlink(missing_ok=True)
    command('reset --hard -q HEAD')
    created = {repo}
    for i in range(TRACKED - 100):
        folder = repo if i < 2000 else repo / module(i)
        if folder not in created:
            folder.mkdir(parents=True, exist_ok=True)
            created.add(folder)
        (folder / f'file-{i}').write_bytes(f'fixture {i}\n'.encode())
    command('-c gc.auto=0 add .')
    command('-c gc.auto=0 -c user.name=Tester -c user.email=test@example.invalid commit -qm "Add application modules"')
    for i in range(2000):
        (repo / f'file-{i}').write_bytes(b'modified\n')
    for i in range(5000):
        (repo / module(i) / f'new-{i}').touch()


def verify(command):
    if int(command('rev-list --count HEAD')) != COMMITS:
        raise ValueError('Incomplete history')
    branches = command("for-each-ref --format='%(objectname)' refs/heads").splitlines()
    if len(branches) != BRANCHES or len(set(branches)) != BRANCHES:
        raise ValueError('Missing or duplicate branch tips')
    paths = command('ls-files').splitlines()
    if len(paths) != TRACKED or sum(p.count(b'/') >= DEPTH for p in paths) < 22000:
        raise ValueError('Incomplete nested checkout')
    return branches
