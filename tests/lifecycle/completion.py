"""Exercise programmable completion by typing Tab in a Windows pseudoconsole."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import K, Terminal


def exercise(root):
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='complete ') as folder:
        cwd = Path(folder)
        (cwd / 'Makefile').write_bytes(b'build-example:\n\t@echo BUILT > marker\n')
        (cwd / 'sample-data').write_bytes(b'completed-filename\n')
        term = Terminal(root, cwd, 'bash')
        with term.stack:
            info = term.run('echo BASH ${BASH_COMPLETION_VERSINFO[*]}; complete -p -D')
            assert b'BASH 2 16 0' in info and b'_comp_complete_load' in info, info[-300:]
            # A here-string adds a newline. The empty pipe fits exactly 4096
            # bytes. A writer cannot wait for the same shell to start reading.
            before = set((root / 'tmp').iterdir())
            for size in (4095, 4096, 11523, 65536):
                result = term.run(f"printf -v value '%0{size}d' 0; "
                                  'IFS= read -r input <<<"$value"; '
                                  'output=$(exec cat <<<"$value"); '
                                  '[[ $input == "$value" && $output == "$value" ]] && '
                                  'echo LENGTH-${#output}')
                assert f'LENGTH-{size}'.encode() in result, result[-300:]
            assert set((root / 'tmp').iterdir()) == before
            for partial, expected in ((b'rsync --dry-ru', b'rsync --dry-run'),
                                      (b'curl --user-ag', b'curl --user-agent')):
                term.write(partial + b'\t')
                term.until(expected)
                term.write(b'\x15\r')
                term.until(term.prompt)
            term.write(b'make build-ex\t\r')
            term.until(term.prompt)
            assert (cwd / 'marker').read_bytes() == b'BUILT\n'
            term.write(b'cat sample-d\t\r')
            term.until(b'completed-filename')
            term.until(term.prompt)
            term.send('exit 0')
            assert K.WaitForSingleObject(term.process, 6000) == 0


if __name__ == '__main__':
    prefix = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    exercise(prefix)
