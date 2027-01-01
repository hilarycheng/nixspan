"""Run actual build rules in directories with spaces under both shells."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def exercise(root, shell):
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='make ') as folder:
        here = Path(folder)
        env = {k: v for k, v in os.environ.items()
               if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
        env.update(PATH='/bin', TERM='xterm-256color', TEMP=folder, TMP=folder)
        args = [root / 'bin' / (shell + '.exe')]
        if shell == 'fish':
            args.extend(['-N', '-P'])

        def run(command, expected=b'', code=0):
            p = subprocess.run([*args, '-c', command], cwd=here, env=env, input=b'', timeout=25,
                               capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
            assert p.returncode == code and expected in p.stdout + p.stderr, (
                shell, command, p.returncode, p.stdout[:320], p.stderr[:480])

        (here / 'Makefile').write_bytes(b"""include common.mk
inputs := $(wildcard *.src)
outputs := $(inputs:.src=.out)
all: merged
merged: $(outputs)
\tcat $^ > $@
%.out: %.src
\t@echo $(PREFIX)$* > $@
\t@cat $< >> $@
.PHONY: clean shell fail nested child
clean:
\trm -f $(outputs) merged
shell:
\t@echo $(shell printf '%s' works)
nested:
\t@$(MAKE) --no-print-directory child
child:
\t@echo child-$(MAKELEVEL)
fail:
\t@false
""")
        (here / 'common.mk').write_bytes(b'PREFIX = task-\n')
        for leaf in ('a', 'b', 'c'):
            (here / (leaf + '.src')).write_bytes(leaf.encode() + b'\n')
        run('make --version', b'GNU Make 4.4.1')
        run('make -n', b'cat a.out b.out c.out')
        assert not (here / 'merged').exists()
        run('make -q', code=1)
        run('make')
        expected = b'task-a\na\ntask-b\nb\ntask-c\nc\n'
        assert (here / 'merged').read_bytes() == expected
        run('make -q')
        run('make shell', b'works')
        run('make nested', b'child-1')
        run('make fail', b'Error 1', 2)
        run('make clean')
        assert not (here / 'merged').exists()
        run('make -j2')
        assert (here / 'merged').read_bytes() == expected
        (here / 'b.src').write_bytes(b'two\n')
        run('make -q', code=1)
        run('make -j2')
        assert (here / 'merged').read_bytes() == expected.replace(b'\nb\n', b'\ntwo\n')
        run('make clean')


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use an isolated test installation')
    for shell in ('fish', 'bash'):
        exercise(root, shell)
