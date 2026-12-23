"""Run with an isolated installation, a JDK and a trusted Maven wrapper directory."""
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile

root, jdk, project = (Path(arg).resolve(strict=True) for arg in sys.argv[1:])
if not __debug__ or root.parent != Path.cwd()/'build' or not root.name.startswith('pooltest-'):
    raise SystemExit('Use an isolated pooltest- installation with assertions enabled')
assert (jdk/'bin/java.exe').is_file()
java = '/'+jdk.drive[0].lower()+jdk.as_posix()[2:]
assert "'" not in java
work = Path(tempfile.mkdtemp(dir=root/'tmp',prefix='console-'))
for name in ['mvnw','.mvn/wrapper/maven-wrapper.properties']:
    (work/name).parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(project/name,work/name)
(work/'Probe.java').write_text('''class Probe {
    public static void main(String[] args) throws Exception {
        System.out.println(args[0]+"|"+System.getenv("NX_VALUE")+"|"+System.in.read());
        System.err.println(System.getenv("JAVA_HOME"));
        System.exit(37);
    }
}
''',encoding='ascii')
env = {k:v for k,v in os.environ.items() if k.upper() in
       ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
env.update(PATH='/bin', TERM='xterm-256color', TMP=str(work), TEMP=str(work))

def check(cmd,code=0):
    p = sp.run([*shell,'-c',prefix+cmd],cwd=work,env=env,input=b'A',capture_output=True,
               timeout=100,creationflags=sp.CREATE_NO_WINDOW)
    assert p.returncode==code,(shell,cmd,p.returncode,p.stdout[-500:],p.stderr[-800:])
    print('PASS',shell[0].stem,cmd,flush=True)
    return p.stdout,p.stderr

for shell in [[root/'bin/fish.exe','-N','-P'],[root/'bin/bash.exe']]:
    prefix = (f"set -gx JAVA_HOME '{java}'; set -gx PATH /bin \"$JAVA_HOME/bin\"; "
              if len(shell)>1 else f"export JAVA_HOME='{java}'; export PATH=\"/bin:$JAVA_HOME/bin\"; ")
    for exe in ['java','java.exe','"$JAVA_HOME/bin/java"','env java']:
        assert b'version "' in check(exe+' -version')[1]
    out,err = check("NX_VALUE=sent java Probe.java 'two words'",37)
    assert out.strip()==b'two words|sent|65' and os.fsdecode(err.strip()).lower()==str(jdk).lower(),(out,err)
    assert b'version "' in check("java -version 2>&1 | cat")[0]
    for cmd in ['./mvnw -v','env MVNW_VERBOSE=true ./mvnw -v']:
        out,err = check(cmd)
        assert b'Apache Maven' in out and b'Java version:' in out,(out[-500:],err[-500:])
