"""Patch only a private copy of the Nixspan backend, before building Fish."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys

root=Path(sys.argv[1])
p=root/'fs.rs'
s=p.read_text(encoding='utf8')
a=s.index('    let mut meta = stat(&file)?;')
b=s.index('\n}',a)
s=s[:a]+'''    stat(&file)
}

// Fish screens command candidates with X_OK before posix_spawn. Unknown
// legacy files need a chance to reach spawn. Only spawn checks the format.
pub(crate) fn candidate(file: &win::File) -> bool {
    unsafe extern "C" {
        fn ns_candidate(file: *mut std::ffi::c_void) -> i32;
    }
    unsafe { ns_candidate(file.as_raw_handle()) == 1 }'''+s[b:]
p.write_text(s,encoding='utf8',newline='\n')
p=root/'unistd.rs'
s=p.read_text()
old='fs::script_shell(&path).is_none()'
assert s.count(old)==1
p.write_text(s.replace(old,'!fs::candidate(&file)'),newline='\n')
