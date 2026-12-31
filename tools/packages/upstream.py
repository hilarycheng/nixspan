"""Reject upstream source patches in the Git index and the exported MINI tree."""
from hashlib import sha256
import json
import os
from pathlib import Path, PurePosixPath
import re
import subprocess as sp

BUILD = re.compile(
    r'(?:CMakeLists\.txt|Makefile(?:\.am|\.in)?|GNUmakefile|configure(?:\.ac|\.in)?|'
    r'Cargo\.(?:toml|lock)|build\.rs|meson\.(?:build|options)|meson_options\.txt|'
    r'build\.gradle(?:\.kts)?|pom\.xml|config\.modules|[\w.-]+\.(?:mk|cmake|m4))', re.I)
SOURCE = r'\.(?:c|cc|cpp|cxx|h|hpp|rs|go|py|java|js|ts|fish|zsh|sh|s|asm|patch|diff)\b'
WRITE = re.compile(
    r'(?-i:\b(?:sed|perl|ruby)\s+(?:-[^\s]+\s+)*(?:-[a-zA-Z]*i[a-zA-Z]*(?=\s|$|\.)|--in-place\b))|'
    r'\b(?:git\s+(?:apply|am)|patch(?:\.exe)?[\x22\x27]?\s+-)|'
    r'\b(?:(?:Set-Content|Add-Content|Out-File)\s+|file\s*\(\s*(?:WRITE|APPEND)\b)', re.I)
CODE = re.compile(
    r'(?:^|[\s\x22\x27])(?:#\s*(?:include|define)\b|(?:pub\s+)?(?:unsafe\s+)?fn\s+\w+\s*\(|'
    r'(?:static\s+)?(?:int|void|char|bool|long)\s+\w+\s*\([^)]*\)\s*\{)|'
    r'^\s*(?:--- |\+\+\+ |@@ -)', re.I)


def recipe(path):
    p = PurePosixPath(path)
    if p.parts[0] == 'tests':
        return BUILD.fullmatch(p.name)
    return (BUILD.fullmatch(p.name) or p.suffix.lower() in {'.sh', '.cmd', '.bat', '.ps1', '.mk'}
            or p.name in {'setup.py', 'build.py'}
            or (p.parts[0] in {'ports', 'tools'} and p.suffix in {'', '.py'}))


INJECTION = re.compile(
    r"""(?:^|[\s="'(:,])(?:[-]include|[-]imacros|[/\-]FI|"""
    r"""--include(?:-file)?=|--wrap[=,]|-D\w+\([^)]*\)=)|-Wl,--wrap[=,]""")


def check_build(text, name=''):
    sources = set()
    for line in text.replace('\\\n', ' ').splitlines():
        if CODE.search(line) and not line.lstrip().startswith(('grep ', 'if grep ', 'if ! grep ')):
            return 'embedded code or patch: ' + line.strip()[:100]
        if line.lstrip().startswith('#'):
            continue
        if INJECTION.search(line):
            # No upstream inputs in the isolated Nixspan delay test.
            if name == 'tools/llvm.sh' and line.split() == ['utility_shells', '/' + 'FItests/lifecycle/slow-start.h']:
                continue
            # Only Bash's own declaration headers for netopen.o.
            if (name == 'ports/bash/5.3.20/rules.mk' and
                    sha256(text.encode()).hexdigest() == 'a0ef1ba09d1fd9ab6e965a1cd814f3ac4ff4903cd5cdcc6fb8414662edb5817b'):
                continue
            return 'forced include or code injection: ' + line.strip()[:100]
        if match := re.match(r'\s*(\w+)\s*=\s*(.*)', line):
            if re.search(SOURCE, match[2], re.I):
                sources.add(match[1])
        # Check the destination, not source arguments or input dependencies.
        targets = re.findall(r'(?<![=>])>>?\s*([^\s;]+)', line)
        if match := re.search(r'\b(?:cp|mv|tee)\s+([^;]+)', line):
            targets.append(match[1].split()[-1])
        if match := re.search(r'\.(?:write_text|write_bytes|open)\s*\(', line):
            if '.open' not in match[0] or re.search(r"""['"][wax]""", line[match.end():]):
                targets.append(line[:match.start()])
        if match := re.search(r'\b(?:copyfile|copy2|copy|rename|move)\([^,]*,\s*([^,)]+)', line):
            targets.append(match[1])
        if match := re.search(r'\bopen\(([^,]+),\s*["\x27][wax]', line):
            targets.append(match[1])
        # A literal patch in the recipe directory is checked independently.
        if re.fullmatch(r'\s*patch (?:-[\w=-]+\s+)*<\s*"\$recipe/[\w.-]+\.(?:patch|diff)"', line):
            continue
        # GNU's pinned maintenance series defines the upstream Bash release.
        if (name == 'ports/bash/5.3.20/build.sh' and
                line.startswith('    patch ') and
                sha256(text.encode()).hexdigest() == '19c31ee2ef98bfdb4771cb0a3b0d56cb880299c319a34e8188530b9088cbdac2'):
            continue
        if WRITE.search(line) or re.search(r'\b(?:fs::write|writeFileSync|writeFile)\s*\(', line):
            dest = line.split()[-1].strip("'\"").split('/')[-1]
            if not BUILD.fullmatch(dest):
                return 'source editing command: ' + line.strip()[:100]
        for target in targets:
            if re.search(r'^(?:["\x27]?\$(?:out|lab)/|prefix / )', target.strip()):
                continue
            if re.search(SOURCE, target, re.I) or any(re.search(r'\b' + s + r'\b', target) for s in sources):
                return 'source write: ' + line.strip()[:100]


def check_patch(text, approved=False):
    # Accept ordinary unified diffs only. Check both sides of every file change.
    old = new = files = 0
    target = None
    build = False
    added = []
    for line in text.splitlines():
        if old or new:
            if line.startswith('\\ No newline'):
                continue
            line = line or ' '  # GNU diff may omit the marker on empty context lines.
            if line[0] not in ' +-':
                return 'invalid patch body'
            old -= line[0] != '+'
            new -= line[0] != '-'
            if min(old, new) < 0:
                return 'invalid patch lengths'
            if build and line.startswith('+'):
                added.append(line[1:])
        elif line.startswith(('--- ', '+++ ')):
            name = line[4:].split('\t')[0]
            path = PurePosixPath(name)
            if path.is_absolute() or '..' in path.parts or '\\' in name or ':' in name:
                return 'unsafe patch path'
            build = bool(BUILD.fullmatch(path.name))
            if not build and not approved:
                return 'upstream target: ' + name
            if line.startswith('--- '):
                target = name.removeprefix('a/')
            elif target != name.removeprefix('b/'):
                return 'renamed patch target'
            else:
                files += 1
                target = None
        elif match := re.match(r'^@@ -\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@', line):
            if not files or target:
                return 'missing patch headers'
            old, new = (int(v or 1) for v in match.groups())
        elif line and not line.startswith(('diff --git ', 'index ', '\\ No newline')):
            return 'unsupported patch format'
    if not files or target or old or new:
        return 'incomplete patch'
    return check_build('\n'.join(added))


def fingerprint(name, data):
    # Bind a verbal exception to one project path and exact patch bytes.
    return sha256(name.encode() + b'\0' + data).hexdigest()


def ledger_path():
    return Path(sp.check_output(['git', 'rev-parse', '--git-path',
                                 'nixspan-upstream.json'], text=True).strip())


def record(path, expected, discussion, verbal_approval):
    # Human attestation only. Never infer consent from a build or a commit.
    name = path.as_posix()
    data = path.read_bytes()
    key = fingerprint(name, data)
    if (path.is_absolute() or '..' in path.parts or path.suffix not in {'.patch', '.diff'}
            or key != expected or not discussion.strip() or not verbal_approval.strip()):
        raise ValueError('Expected exact patch ID, discussion and explicit verbal approval')
    enforce([(name, data)], {key})
    ledger = ledger_path()
    records = json.loads(ledger.read_text(encoding='utf-8')) if ledger.exists() else {}
    records[key] = dict(path=name, discussion=discussion, verbal_approval=verbal_approval)
    ledger.write_text(json.dumps(records, indent=2), encoding='utf-8')


def approvals():
    # Never accept approvals from a checkout, a patch or a build recipe.
    ledger = ledger_path()
    if not ledger.exists():
        return set()
    records = json.loads(ledger.read_text(encoding='utf-8'))
    if not isinstance(records, dict):
        raise ValueError('Invalid upstream approval ledger')
    for key, record in records.items():
        if (not re.fullmatch('[0-9a-f]{64}', key) or not isinstance(record, dict)
                or not all(isinstance(record.get(k), str) and record[k].strip()
                           for k in ('discussion', 'verbal_approval'))):
            raise ValueError('Missing discussion or verbal approval evidence')
    return set(records)


def relevant(name):
    return (recipe(name) or name.lower().endswith(('.patch', '.diff'))
            or PurePosixPath(name).parts[0] in {'ports', 'tools'})


def is_patch(name, data):
    return name.lower().endswith(('.patch', '.diff')) or data.startswith((b'diff --git ', b'--- '))


def enforce(inputs, approved=()):
    errors = []
    patches = {}
    for name, data in inputs:
        if name.lower().startswith('ports/awk/'):
            errors.append(f'{name}: only the GNU gawk port may provide awk')
            continue
        patch = is_patch(name, data)
        if not patch and not recipe(name):
            continue
        text = data.decode('utf-8-sig')
        if '\x00' in text:
            raise ValueError(f'Binary build input: {name}')
        if patch:
            key = fingerprint(name, data)
            patches[name] = key
            reason = check_patch(text, key in approved)
            if reason and reason.startswith('upstream target'):
                reason += f' (requires verbal approval, id {key})'
        else:
            reason = check_build(text, name)
        if reason:
            errors.append(f'{name}: {reason}')
    if errors:
        raise ValueError('Upstream source changes prohibited:\n' + '\n'.join(errors))
    return patches


def staged():
    names = sp.check_output(['git', 'diff', '--cached', '--name-only', '--no-renames',
                             '--diff-filter=AMT', '-z']).decode().split('\0')
    for name in filter(None, names):
        p = PurePosixPath(name)
        if set(p.parts[:-1]) & {'vendor', 'third_party', 'third-party'} and not BUILD.fullmatch(p.name):
            raise ValueError(f'Use a separately reviewed patch for vendored sources: {name}')
    enforce(((name, sp.check_output(['git', 'show', ':' + name]))
             for name in names if name and relevant(name)), approvals())


def source_files(root):
    def fail(error):
        raise error

    for folder, dirs, files in os.walk(root, onerror=fail):
        base = Path(folder)
        if base == root:
            dirs[:] = [d for d in dirs if d not in {'.git', 'build', 'dist', 'previous'}]
        for item in dirs + files:
            path = base / item
            if path.is_symlink() or getattr(path, 'is_junction', lambda: False)():
                raise ValueError(f'Unexpected build symlink: {path}')
        for item in sorted(files):
            path = base / item
            if not path.is_file():
                raise ValueError(f'Unexpected build input: {path}')
            yield path.relative_to(root).as_posix(), path


def tree(root, approved=()):
    return enforce(((name, path.read_bytes()) for name, path in source_files(root) if relevant(name)), approved)
