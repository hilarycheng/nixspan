"""Local shell scripts in an isolated SDK installation."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile

root = Path(sys.argv[1]).resolve(strict=True)
if not __debug__ or root.parent != Path.cwd()/'build' or not root.name.startswith('pooltest-'):
    raise SystemExit('Use an isolated pooltest- installation with assertions enabled')
env = {k:v for k,v in os.environ.items() if k.upper() in
       ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
cwd = Path(tempfile.mkdtemp(dir=root/'tmp', prefix='script-'))
env.update(PATH='/bin', TERM='xterm-256color', TMP=str(cwd), TEMP=str(cwd))

def run(cmd, expected=0, output=None, data=b'', directory=cwd):
    p = sp.run([*shell, '-c', cmd], cwd=directory, env=env, input=data, capture_output=True,
               creationflags=sp.CREATE_NO_WINDOW, timeout=15)
    assert (p.returncode==expected if expected is not None else p.returncode!=0), (
        shell, cmd, p.returncode, p.stdout, p.stderr)
    if output is not None:
        assert p.stdout==output, (shell,cmd,p.stdout,p.stderr)

(cwd/'mvnw').write_bytes(b'#!/bin/sh\nprintf "%s|%s|%s|%s\\n" "$0" "$1" "$2" "$NX_TEST"\n')
(cwd/'gradlew').write_bytes(b'#!/usr/bin/env bash\nexit 37\n')
(cwd/'two words.sh').write_bytes(b'#! /bin/bash\r\nprintf "%s\\n" "$@"\n')
(cwd/'stream').write_bytes(b'#!/usr/bin/sh\nread -r line\nprintf "%s\\n" "$line"\n')
(cwd/'nested').write_bytes(b'#!/bin/bash\n./gradlew\n')
(cwd/'\u9999\u6e2f').write_bytes(b'#!/usr/bin/env sh\nprintf "%s\\n" "$1"\n')
(cwd/'sub').mkdir()
(cwd/'sub'/'run').write_bytes(b'#!/bin/bash\n/bin/echo nested\n')
for name, header in [('plain',b''),('fake.sh',b'#!/missing/bash\n'),
                     ('bad',b'#!/bin/bash -c\n'),('escape',b'#!/usr/bin/env cmd.exe\n'),
                     ('long',b'#!'+b' '*260+b'/bin/sh\n')]:
    (cwd/name).write_bytes(header+b'echo unexpected > ran\n')
for shell in [[root/'bin/fish.exe','-N','-P'],[root/'bin/bash.exe']]:
    run('test -x ./mvnw')
    run('/bin/stat -c %a mvnw plain',output=b'700\n600\n')
    run('/bin/find . -name mvnw -perm -100',output=b'./mvnw\n')
    run('./\u9999\u6e2f \'\u4e2d\u6587\'',output='\u4e2d\u6587\n'.encode())
    run('./mvnw first second > capture')
    assert (cwd/'capture').read_bytes()==b'./mvnw|first|second|\n'
    run("NX_TEST=inherited ./mvnw 'clean install' 'a;b'", output=b'./mvnw|clean install|a;b|inherited\n')
    run("env NX_TEST=verbose ./mvnw 'clean install' 'a;b'", output=b'./mvnw|clean install|a;b|verbose\n')
    run('env ./gradlew',37)
    run('env ./sub/run | /bin/cat',output=b'nested\n')
    run('./gradlew',37)
    run('./nested',37)
    run("'./two words.sh' -c 'echo literal'",output=b'-c\necho literal\n')
    run('./sub/run | /bin/cat', output=b'nested\n')
    run('./stream',output=b'from stdin\n',data=b'from stdin\n')
    for name in ['plain','fake.sh','bad','escape','long']:
        run('test -x ./'+name,1)
        run('./'+name,None)
        run('env ./'+name,None)
        assert not (cwd/'ran').exists()
    # Maven restores its logical cwd after resolving its home in a subshell.
    # Both the project and its parent are outside the configured mounts.
    with tempfile.TemporaryDirectory(dir=root.parent, prefix='external project ') as tmp:
        project = Path(tmp)/'nested'
        project.mkdir()
        (project.parent/'marker').write_bytes(b'outside\n')
        drive = '/'+project.drive[0].lower()
        parent = drive+project.parent.as_posix()[2:]
        run(f"/bin/cat '{parent}/marker'", output=b'outside\n')
        run(f"cd '{parent}' && /bin/cat marker", output=b'outside\n')
        run(f"cd {drive} && /bin/cat '{parent}/marker'", output=b'outside\n')
        run('/bin/cat ../marker', output=b'outside\n', directory=project)
        (project/'restore').write_bytes(
            b'#!/bin/sh\nsaved=$(pwd)\nbase=$(cd /tmp && pwd) || exit 10\n'
            b'cd "$saved" || exit 11\n[ "$PWD" = "$saved" ] || exit 12\n'
            b'cd .. || exit 13\n'
            b'echo restored\n')
        run('./restore', output=b'restored\n', directory=project)
