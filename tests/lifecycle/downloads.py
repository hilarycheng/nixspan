"""Integration test against Maven Central in an isolated installation."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import hashlib
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile

root = Path(sys.argv[1]).resolve(strict=True)
if not __debug__ or root.parent != Path.cwd()/'build' or not root.name.startswith('pooltest-'):
    raise SystemExit('Use an isolated pooltest- installation with assertions enabled')
url = ('https://repo.maven.apache.org/maven2/org/apache/maven/apache-maven/'
       '3.9.9/apache-maven-3.9.9-bin.zip')
digest = ('8beac8d11ef208f1e2a8df0682b9448a9a363d2ad13ca74af43705549e72e74c'
          '9378823bf689287801cbbfc2f6ea9596201d19ccacfdfb682ee8a2ff4c4418ba')
env = {k:v for k,v in os.environ.items() if k.upper() in
       ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
cwd = Path(tempfile.mkdtemp(dir=root/'tmp',prefix='https-'))
env.update(PATH='/bin', TERM='xterm-256color', TMP=str(cwd), TEMP=str(cwd))

def run(cmd, expected=0):
    p = sp.run([*shell,'-c',cmd], cwd=cwd, env=env, input=b'', capture_output=True,
               creationflags=sp.CREATE_NO_WINDOW, timeout=90)
    assert p.returncode == expected, (shell,cmd,p.returncode,p.stdout[:250],p.stderr[-1200:])
    return p.stdout

(cwd/'mvnw').write_text('#!/bin/sh\nset -e\ntest "$MVNW_VERBOSE" = true\n'
    'dir=$(mktemp -d)\ntrap \'rm -rf "$dir"\' EXIT\n'
    'wget "$1" -O "$dir/maven.zip"\ncat "$dir/maven.zip"\n', encoding='ascii', newline='\n')
for shell in [[root/'bin/fish.exe','-N','-P'],[root/'bin/bash.exe']]:
    version = run('wget --version')
    assert b'GNU Wget' in version and b'+ssl/openssl' in version.lower(), version[:400]
    assert b'OpenSSL/' in run('curl -q --version')
    assert run('wget --quiet '+url+'.sha512 -O -').strip() == digest.encode()
    target = f'/tmp/{cwd.name}/curl sum'
    run(f"curl -q -fsS -o '{target}' {url}.sha512")
    assert (cwd/'curl sum').read_text().strip() == digest
    (cwd/'curl sum').unlink()
    payload = run('env MVNW_VERBOSE=true ./mvnw '+url)
    assert hashlib.sha512(payload).hexdigest() == digest, len(payload)
