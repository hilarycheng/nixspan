"""Test the opt-in Native Bash package against the same loopback peers as Fish."""
from argparse import ArgumentParser
from importlib import import_module
import os
import re

clients = import_module('fish-clients')
peer = clients.peer


def exercise(tty, connect):
    tty.read_until(rb'\x1b\[(?:0)?m ?\$', timeout=40)
    ready = tty.command('PS1="NS_READY_$$>"')
    pid = re.search(r'NS_READY_(\d+)>', ready)[1]
    tty.command('echo "$BASH_VERSION $-"; command -v nc telnet curl',
                r'\n5\.3\.20\(1\)-release \w*i\w*\n/bin/nc\n/bin/telnet\n/bin/curl\n')
    tty.command("nc -l invalid 2>/dev/null; echo REFUSED=$?", r'\nREFUSED=1\n')
    tty.command("telnet -a 2>/dev/null; echo REFUSED=$?", r'\nREFUSED=1\n')
    tty.command('curl -q --version <&-; echo CLOSED=$?', r'\nCLOSED=126\n')
    tty.command('mkdir "\u9999\u6e2f test" && cd "\u9999\u6e2f test" && pwd', '\\n/c/.*/\u9999\u6e2f test\\n')
    # The nested interpreter must receive the same launch capability.
    tty.command("bash -c 'curl -q --version >version' && grep -q Windows version; echo NEST=$?",
                r'\nNEST=0\n')
    print('PASS Bash client discovery, closed input rejection and nested launch in a Unicode cwd', flush=True)
    tty.command(r"printf 'A\x00\r\n\x1aZ%131073s' '' >data; wc -c <data", r'\n131079\n')
    with peer(connect, clients.BINARY) as port:
        tty.command(f'cat data | nc 127.0.0.1 {port} | cmp - data; echo DATA="${{PIPESTATUS[*]}}"',
                    r'\nDATA=0 0 0\n')
    print('PASS Bash binary echo and half-close across two Native pipes', flush=True)
    clients.telnet_checks(tty, connect, 'echo TEL="${PIPESTATUS[*]}"',
                          '\nTEL=0\n', '\nTEL=0 0\n', '\nTEL=1 0\n')
    clients.curl_checks(tty, connect, 'echo HTTP="${PIPESTATUS[*]}"',
                        r'\nfrom-loopback\nHTTP=0 0 0\n', r'\nHTTP=22 0 1\n')
    tty.command('test -s errors; echo DIAG=$?', r'\nDIAG=0\n')
    with peer(connect, clients.INTERRUPT) as port:
        tty.send(f'nc 127.0.0.1 {port} | cat')
        tty.read_until(rb'INTERRUPT_READY')
        os.write(tty.fd, b'\x03')
        tty.read_until(rb'NS_READY_[0-9]+>')
        tty.command('echo INT=$? "${PIPESTATUS[*]}" PID=$$', rf'\nINT=130 130 130 PID={pid}\n')
    tty.command('rm data errors version && cd .. && rmdir "\u9999\u6e2f test"; echo CLEAN=$?', r'\nCLEAN=0\n')
    tty.exit(37, marker=rb'NS_EXIT_37')
    print('PASS Ctrl+C stops both stages, closes the socket and preserves Bash', flush=True)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('launcher')
    parser.add_argument('--observer', required=True, help='SSH wrapper for the same ordinary user')
    args = parser.parse_args()
    session = clients.terminal.Terminal(args.launcher)
    try:
        exercise(session, args.observer)
    finally:
        session.close()
