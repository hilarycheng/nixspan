"""Assemble the upstream terminal manuals for the installed releases."""
from pathlib import Path
import re
import shutil
import sys
import tarfile
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fish import FISH_SHA256, VERSION, manuals, verify

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / 'build'
TOOLS = BUILD / 'win-tools-src'
OUT = BUILD / 'manuals'
GIT_SHA = 'f0b0bf89264b9bd2e1c640363e7529643989da76281600473c50745cd34a607f'


def source(path, digest):
    verify(path, digest)
    return tarfile.open(path)


def collect(work, stage, generated):
    man = stage / 'man'
    licenses = stage / 'licenses/nixspan-man-pages'
    licenses.mkdir(parents=True)
    for section in ('1', '5', '7'):
        (man / ('man' + section)).mkdir(parents=True)

    def save(name, data):
        if not re.fullmatch(r'[a-zA-Z0-9_.+-]+\.[157](fish)?', name):
            raise ValueError(name)
        section = name.rsplit('.', 1)[1][0]
        with (man / ('man' + section) / name).open('xb') as dest:
            dest.write(data)

    programs = (ROOT / 'ports/coreutils/9.7/build.sh').read_text().split('gnu_programs=(', 1)[1].split(')', 1)[0]
    with source(BUILD / 'upstream/coreutils_9.7.orig.tar.xz',
                'e8bb26ad0293f9b5a1fc43fb42ba970e312c66ce92c1b0b16713d7500db251bf') as arc:
        (licenses / 'coreutils').write_bytes(arc.extractfile('coreutils-9.7/COPYING').read())
        for tool in programs.split():
            save(tool + '.1', arc.extractfile('coreutils-9.7/man/' + tool + '.1').read())
    with source(BUILD / 'bash/upstream/bash-5.3.tar.gz',
                '0d5cd86965f869a26cf64f4b71be7b96f90a3ba8b3d74e27e8e9d9d5550f31ba') as arc:
        (licenses / 'bash').write_bytes(arc.extractfile('bash-5.3/COPYING').read())
        save('bash.1', arc.extractfile('bash-5.3/doc/bash.1').read())
    with source(BUILD / 'openssh/openssh-10.6p2.tar.gz',
                '9ae44872090cf2f06b3cf9ff147e7f16f309671340763ed2f99248398ae29d5b') as arc:
        (licenses / 'openssh').write_bytes(arc.extractfile('openssh-10.6p2/LICENCE').read())
        for name in ('ssh.1', 'ssh-agent.1', 'ssh-add.1', 'scp.1', 'sftp.1', 'ssh-keygen.1', 'ssh_config.5'):
            save(name, arc.extractfile('openssh-10.6p2/' + name).read())
    with source(TOOLS / 'htop-3.5.3.tar.xz',
                'a8b164386494cb85bb255a415a3f5f80afe7a0c4491da5d113b3a0f951087e65') as arc:
        (licenses / 'htop').write_bytes(arc.extractfile('htop-3.5.3/COPYING').read())
        template = arc.extractfile('htop-3.5.3/htop.1.in').read()
        save('htop.1', template.replace(b'@PACKAGE_STRING@', b'htop 3.5.3'))
    # These archives each have one top-level source directory.
    names = {'grep.in.1': 'grep.1', 'less.nro': 'less.1', 'file.man': 'file.1',
             'magic.man': 'magic.5', 'python.man': 'python.1'}
    for line in Path(__file__).with_name('sources.txt').read_text().splitlines():
        if line.startswith('#'):
            continue
        digest, path, notices, *pages = line.split()
        with source(BUILD / path, digest) as arc:
            files = {m.name.partition('/')[2]: m for m in arc if m.isfile()}
            for notice in notices.split(','):
                name = Path(path).name.split('.tar.')[0] + '-' + Path(notice).name
                (licenses / name).write_bytes(arc.extractfile(files[notice]).read())
            for pattern in pages:
                matches = [p for p in files if Path(p).match(pattern) and p.count('/') == pattern.count('/')]
                if not matches:
                    raise ValueError((path, pattern))
                for page in matches:
                    name = Path(page).name
                    data = arc.extractfile(files[page]).read()
                    if name == 'grep.in.1':
                        data = data.replace(b'@VERSION@', b'3.12')
                    if name in ('file.man', 'magic.man'):
                        data = data.replace(b'__CSECTION__', b'1').replace(b'__FSECTION__', b'5')
                        data = data.replace(b'__VERSION__', b'5.48').replace(b'__MAGIC__', br'embedded\~magic')
                    save(names.get(name, name), data)
    # Upstream ships these two as generator inputs, without a rendered page.
    for tool in ('curl', 'wget'):
        data = (generated / (tool + '.1')).read_bytes()
        if b'.TH ' not in data or len(data) < 20000:
            raise ValueError(tool)
        save(tool + '.1', data)
    with source(BUILD / 'git/git-2.56.1.tar.xz', GIT_SHA) as arc:
        (licenses / 'git').write_bytes(arc.extractfile('git-2.56.1/COPYING').read())
    with source(TOOLS / 'git-manpages-2.56.1.tar.xz',
                '6ea093f15745a9ac85fe1b1d4fe488413d54e68d0fcb10bab62f047f362cf6de') as arc:
        for entry in arc:
            if entry.isfile():
                save(Path(entry.name).name, arc.extractfile(entry).read())
    with source(BUILD / f'fish/fish-{VERSION}.tar.xz', FISH_SHA256) as arc:
        (licenses / 'fish').write_bytes(arc.extractfile(f'fish-{VERSION}/COPYING').read())
    manuals(BUILD, work, work / 'fish-pages')
    for page in sorted((work / 'fish-pages').glob('*.1')):
        # Keep both manuals for builtins that also ship as GNU executables.
        name = page.name + 'fish' if (man / 'man1' / page.name).exists() else page.name
        save(name, page.read_bytes())


if __name__ == '__main__':
    OUT.mkdir(exist_ok=True)
    target = OUT / 'stage'
    if OUT.resolve() != OUT or target.resolve() != target:
        sys.exit('Use a private build directory')
    with TemporaryDirectory(dir=OUT) as folder:
        work = Path(folder)
        collect(work, work / 'stage', Path(sys.argv[1]))
        if target.exists():
            shutil.rmtree(target)
        (work / 'stage').rename(target)
        print('PASS', len(list((target / 'man').glob('man*/*'))), 'terminal manuals')
