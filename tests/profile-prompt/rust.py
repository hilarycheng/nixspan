"""Stage probes in the test copy of Nixspan's Rust POSIX backend."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys

def patch(root):
    def edit(file, key, text):
        p = root / (file + '.rs')
        s = p.read_text()
        assert s.count(key) == 1, key
        p.write_text(s.replace(key, text), newline='\n')
    edit('spawn', '    if pid.is_null() || cmd.is_null()', '''    unsafe extern "C" { fn flow_begin(); }
    unsafe { flow_begin() };
    if pid.is_null() || cmd.is_null()''')
    edit('process', '            drop(child);\n            return Ok(Some((pid, status)));', '''            drop(child);
            unsafe extern "C" { fn flow_done(pid: i32); }
            unsafe { flow_done(pid) };
            return Ok(Some((pid, status)));''')

if __name__ == '__main__':
    patch(Path(sys.argv[1]))
