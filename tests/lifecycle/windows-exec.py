"""Run with an isolated installation, a JDK and a trusted Maven wrapper directory."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from java_fixture import stage
from interrupt import env_for
from offline import wait_for_pool


def exercise(root, jdk, work, offline):
    assert (jdk / 'bin/java.exe').is_file()
    java = '/' + jdk.drive[0].lower() + jdk.as_posix()[2:]
    assert "'" not in java
    (work / 'Probe.java').write_text('''class Probe {
    public static void main(String[] args) throws Exception {
        String line = args[0]+"|"+System.getenv("NX_VALUE")+"|"+System.in.read();
        System.out.write(line.getBytes(java.nio.charset.StandardCharsets.UTF_8));
        System.out.flush();
        System.err.println(System.getenv("JAVA_HOME"));
        System.exit(37);
    }
}
''', encoding='ascii')
    env = env_for(root, work)

    # The Windows Java launcher can translate arguments through the system
    # code page. Compare the same binary directly and test UTF-8 input separately.
    direct = sp.run([jdk / 'bin/java.exe', 'Probe.java', '\u9999\u6e2f test'], cwd=work, input=b'A',
                    env=dict(env, NX_VALUE='sent', JAVA_HOME=str(jdk)), capture_output=True,
                    timeout=100, creationflags=sp.CREATE_NO_WINDOW)
    assert direct.returncode == 37 and direct.stdout.endswith(b' test|sent|65'), direct
    if direct.stdout != '\u9999\u6e2f test|sent|65'.encode():
        print('LIMIT Windows Java argument conversion', direct.stdout, flush=True)

    def check(cmd, code=0):
        p = sp.run([*shell, '-c', prefix + cmd], cwd=work, env=env, input=b'A', capture_output=True,
                   timeout=100, creationflags=sp.CREATE_NO_WINDOW)
        assert p.returncode == code, (shell, cmd, p.returncode, p.stdout[-500:], p.stderr[-800:])
        return p.stdout, p.stderr

    for shell in [[root / 'bin/fish.exe', '-N', '-P'], [root / 'bin/bash.exe']]:
        fish = shell[0].stem == 'fish'
        prefix = (f"set -gx JAVA_HOME '{java}'; set -gx PATH /bin \"$JAVA_HOME/bin\"; "
                  if fish else f"export JAVA_HOME='{java}'; export PATH=\"/bin:$JAVA_HOME/bin\"; ")
        if offline:
            # Bash deliberately imports only selected Windows variables.
            cache = '/tmp/' + work.name + '/m2'
            prefix += f'set -gx MAVEN_USER_HOME {cache}; ' if fish else f'export MAVEN_USER_HOME={cache}; '
        for exe in ['java', 'java.exe', '"$JAVA_HOME/bin/java"', 'env java']:
            assert b'version "' in check(exe + ' -version')[1]
        out, err = check("NX_VALUE=sent java Probe.java 'two words'", 37)
        assert out == b'two words|sent|65' and err.strip() == direct.stderr.strip(), (out, err)
        out, _ = check("NX_VALUE=sent java Probe.java '\u9999\u6e2f test'", 37)
        assert out == direct.stdout, (out, direct.stdout)
        out, _ = check("NX_VALUE='\u9999\u6e2f test' java Probe.java argument", 37)
        assert out == 'argument|\u9999\u6e2f test|65'.encode(), out
        assert b'version "' in check("java -version 2>&1 | cat")[0]
        for cmd in ['./mvnw -v', 'env MVNW_VERBOSE=true ./mvnw -v']:
            out, err = check(cmd)
            assert b'Apache Maven' in out and b'Java version:' in out, (out[-500:], err[-500:])
            if offline:
                assert b'Apache Maven 3.9.16' in out and b'Java version: 25.0.5.1' in out, out[-500:]


if __name__ == '__main__':
    if not __debug__ or len(sys.argv) != 4:
        sys.exit('Use a test prefix followed by JDK and wrapper directories or --offline CACHE')
    root = Path(sys.argv[1]).resolve(strict=True)
    if root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use an isolated pooltest- installation with assertions enabled')
    project = Path(sys.argv[3]).resolve(strict=True)
    offline = sys.argv[2] == '--offline'
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='console-') as scratch:
        work = Path(scratch)
        if offline:
            jdk = stage(project, work)
        else:
            jdk = Path(sys.argv[2]).resolve(strict=True)
            for name in ['mvnw', '.mvn/wrapper/maven-wrapper.properties']:
                (work / name).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(project / name, work / name)
        try:
            exercise(root, jdk, work, offline)
        finally:
            wait_for_pool(root)
