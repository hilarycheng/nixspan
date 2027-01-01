"""Compile, test, package and execute a real offline Maven project on MINI."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import re
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1] / 'tools/packages')]
from rules import maven_cases
from interrupt import env_for

POM = """<project xmlns="http://maven.apache.org/POM/4.0.0">
<modelVersion>4.0.0</modelVersion>
<groupId>local.nixspan</groupId><artifactId>helloworld</artifactId><version>1.0.0</version>
<properties><maven.compiler.release>21</maven.compiler.release></properties>
<build><finalName>helloworld</finalName><plugins>
<plugin><artifactId>maven-compiler-plugin</artifactId><version>3.13.0</version></plugin>
<plugin><artifactId>maven-jar-plugin</artifactId><version>3.4.2</version>
<configuration><archive><manifest><mainClass>HelloWorld</mainClass></manifest></archive></configuration>
</plugin></plugins></build></project>
"""
JAVA = """public class HelloWorld {
    public static void main(String[] args) {
        System.out.println("Hello World!");
    }
}
"""


def posix(path):
    return '/' + path.drive[0].lower() + path.as_posix()[2:]


def exercise(root, project, jdk, maven, version, shell, home):
    path = f'/bin:{posix(jdk)}/bin:{posix(maven)}/bin'
    env = env_for(root, project)
    if shell == 'cmd':
        env = dict(os.environ, JAVA_HOME=str(jdk), PATH=f'{jdk}/bin;{maven}/bin;' + os.environ['PATH'])
        args = ['cmd.exe', '/d', '/c']
    elif shell == 'fish':
        prefix = f"set -gx JAVA_HOME '{home}'; set -gx PATH " + ' '.join(f"'{p}'" for p in path.split(':')) + '; '
        args = [root / 'bin/fish.exe', '-N', '-P', '-c']
    else:
        prefix = f"export JAVA_HOME='{home}' PATH='{path}'; "
        args = [root / 'bin/bash.exe', '-c']

    def check(command, match):
        if shell == 'cmd':
            command = command.replace('mvn ', 'mvn.cmd ')
        elif shell == 'zsh':
            command = prefix + "zsh -f -c '" + command + "'"
        else:
            command = prefix + command
        result = sp.run([*args, command], cwd=project, env=env, input=b'', capture_output=True, timeout=180)
        out = result.stdout + result.stderr
        if result.returncode or not re.search(match, out) or b'malloc failed' in out:
            raise RuntimeError((shell, command, result.returncode, out[-1500:]))
        return out

    check('javac -version', rb'javac 21\b')
    check('java -version', rb'version "21\b')
    output = check('mvn -v', b'Apache Maven ' + re.escape(version.encode()))
    if not re.search(rb'Java version: 21\b', output) or str(jdk).lower().encode() not in output.lower():
        raise RuntimeError(('Wrong Maven JDK', output))
    check('mvn -o -B clean test package', b'BUILD SUCCESS')
    if not (project / 'target/helloworld.jar').is_file():
        raise RuntimeError('Missing JAR')
    check('java -jar target/helloworld.jar', rb'(?m)^Hello World!\r?$')


def bash_drive_paths(root, project, jdk):
    java = jdk / 'bin/java.exe'
    for path in (str(java), java.as_posix()):
        quoted = "'" + path.replace("'", "'\\''") + "'"
        result = sp.run([root / 'bin/bash.exe', '-c', quoted + ' -version'], cwd=project,
                        env=env_for(root, project), input=b'', capture_output=True, timeout=30)
        if result.returncode or b'version "21' not in result.stderr:
            raise RuntimeError((path, result.returncode, result.stderr[-500:]))


def main(root):
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Expected a disposable installation')
    jdk = Path(os.environ.get('JAVA_HOME') or Path.home() / 'Program Files/Java/jdk-21')
    if not jdk.is_absolute() or not jdk.drive.endswith(':') or ' ' not in str(jdk):
        sys.exit('Expected a Windows JDK path containing spaces')
    for name in ('java.exe', 'javac.exe'):
        (jdk / 'bin' / name).resolve(strict=True)
    with TemporaryDirectory(dir=root / 'tmp', prefix='Hello World ') as tmp:
        project = Path(tmp)
        bash_drive_paths(root, project, jdk)
        (project / 'pom.xml').write_text(POM, encoding='ascii')
        source = project / 'src/main/java'
        source.mkdir(parents=True)
        (source / 'HelloWorld.java').write_text(JAVA, encoding='ascii')
        failures = []
        for version, shell, style in maven_cases():
            try:
                maven = Path.home() / ('apache-maven-' + version)
                for name in ('mvn', 'mvn.cmd'):
                    (maven / 'bin' / name).resolve(strict=True)
                home = str(jdk) if style == 'windows' else posix(jdk)
                exercise(root, project, jdk, maven, version, shell, home)
            except Exception as error:
                error.add_note(f'Maven {version}, {shell}, {style}')
                failures.append(error)
        if failures:
            raise ExceptionGroup('Maven checks failed', failures)


if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve(strict=True))
