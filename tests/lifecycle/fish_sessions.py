"""Exercise simultaneous interactive Fish sessions in a disposable installation."""
from contextlib import ExitStack
import ctypes as c
from pathlib import Path
from tempfile import TemporaryDirectory
import time

from interrupt import K, Terminal, pool_status
from leases import settled
from offline import wait_for_pool
from process_memory import counters, find_process
from rules import installed_tools, require, session_growth

TASKS = (
    'command git --version',
    'command cat input',
    'command sort input',
    'command head -n 1 input',
    'command tail -n 1 input',
    'command tr a-z A-Z < input',
    'command grep beta input',
    'command sed s/beta/done/ input',
    'command bash -c "echo bash"',
    'command zsh -f -c "echo zsh"',
)
TOOLS = 'git cat sort head tail tr grep sed bash zsh sleep pacman uname wc'


def start(root, work, index):
    cwd = work / str(index)
    cwd.mkdir(exist_ok=True)
    (cwd / 'input').write_bytes(b'beta\nalpha\n')
    (cwd / f'owner-{index}').touch()
    script = f"""test -f owner-$NX_TASK; or return 1
for tool in {TOOLS}
    command -q $tool; or begin; echo missing-$tool; return 1; end
end
{TASKS[index]} > result; or return 1
command cat input | command wc -l > count
test "$pipestatus" = "0 0"; or return 1
echo DONE-$NX_TASK-$fish_pid
"""
    (cwd / 'task.fish').write_bytes(script.encode())
    init = ('source /etc/fish/nixspan.fish; '
            'test (functions --details fish_prompt) = /usr/share/omf/themes/default/functions/fish_prompt.fish; '
            f'or exit 1; set -gx NX_TASK {index}; functions -c fish_prompt original_prompt; '
            'function fish_prompt; original_prompt; echo -n NXRD$fish_pid">"; end')
    return Terminal(root, cwd, 'fish', command=[root/'bin/fish.exe', '-N', '-i', '-C', init],
                    ready=rb'NXRD[0-9]+>')


def batch(terms):
    expected = [b'git version ', b'beta\nalpha', b'alpha\nbeta', b'beta', b'alpha',
                b'BETA\nALPHA', b'beta', b'done\nalpha', b'bash', b'zsh']
    for term in terms:
        for file in ('result', 'count'):
            (term.cwd / file).unlink(missing_ok=True)
        term.send('source task.fish')
    for term in terms:
        index = int(term.cwd.name)
        output = term.until(term.prompt, 40)[0]
        marker = f'DONE-{index}-'.encode() + term.prompt[4:-1]
        require(marker in output and b'malloc failed' not in output and b'Out of memory' not in output,
                (index, output[-450:]))
        result = (term.cwd / 'result').read_bytes().strip()
        require(result.startswith(expected[0]) if index == 0 else result == expected[index], (index, result))
        require((term.cwd / 'count').read_bytes().strip() == b'2', index)


def stop(term, crash=False):
    if crash:
        # Use only the child handle returned by this test's CreateProcessW.
        require(K.TerminateProcess(term.process, 71), 'Cannot interrupt test Fish')
    else:
        term.send('exit 0')
    code = c.c_uint32()
    require(K.WaitForSingleObject(term.process, 10000) == 0 and
            K.GetExitCodeProcess(term.process, c.byref(code)) and
            code.value == (71 if crash else 0), ('Fish exit', code.value))
    term.stack.close()


def interrupt_owner(terms, pool):
    for term in terms:
        term.send('command sleep 3; and echo ALIVE-$fish_pid')
    deadline = time.monotonic() + 8
    while pool_status(terms[1])['active'] < len(terms):
        require(time.monotonic() < deadline, 'No concurrent jobs during crash test')
        time.sleep(.05)
    print('Ten active jobs. Terminating the first test Fish', flush=True)
    stop(terms[0], crash=True)
    for term in terms[1:]:
        out = term.until(term.prompt, 20)[0]
        require(b'ALIVE-' + term.prompt[4:-1] in out, ('Interrupted sibling', out[-300:]))
    require(K.WaitForSingleObject(pool, 0) == 258, 'Original pool exited')
    batch(terms[1:])
    print('PASS first Fish terminated, nine active siblings and original pool survived', flush=True)


def check(root):
    wait_for_pool(root)
    inventory = installed_tools(root)
    require(inventory, 'Missing package records')
    print('Verified', len(inventory), 'installed tools and modules', flush=True)
    with TemporaryDirectory(dir=root/'tmp', prefix='sessions-') as tmp, ExitStack() as stack:
        work = Path(tmp)

        def launch(i):
            term = start(root, work, i)
            stack.enter_context(term.stack)
            return term

        terms = [launch(i) for i in range(len(TASKS))]
        require(len({term.prompt for term in terms}) == 10, 'Expected ten distinct shells')
        batch(terms)
        pool = find_process(terms[1], "nxpool")
        print('PASS ten Fish sessions and tools', TOOLS, flush=True)
        interrupt_owner(terms, pool)
        terms[0] = launch(0)
        batch(terms)
        samples = []
        for i in range(21):
            if i:
                for _ in range(5):
                    batch(terms)
            # Let Fish finish asynchronous highlighting and release idle I/O threads.
            time.sleep(1.25)
            state = settled(terms[1])
            require(not state['errors'] and K.WaitForSingleObject(pool, 0) == 258, state)
            row = [counters(term.process) for term in terms] + [(state['private_kib'], state['handles'])]
            samples.append(row)
            print('Fish and pool KiB/handles', i, row, flush=True)
        for term in terms:
            stop(term)
    wait_for_pool(root)
    require(installed_tools(root) == inventory, 'Installed tools changed')
    print('PASS closed all test sessions and checked installed tools again', flush=True)
    session_growth(samples)
    print('PASS concurrent Fish memory, handles, restart and clean shutdown', flush=True)
