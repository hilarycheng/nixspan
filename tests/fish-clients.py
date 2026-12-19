"""Exercise Fish clients with one-shot, loopback-only peers in the Windows guest."""
from argparse import ArgumentParser
from contextlib import contextmanager
from importlib import import_module
import os
import re
import select
import subprocess

terminal = import_module('fish-terminal')

# The guest needs only Windows PowerShell. Restrict each peer to one connection,
# bounded input and fixed replies. No terminal text goes into the PowerShell code.
OPEN = r"""
$ErrorActionPreference='Stop';
$p=Get-Process -Id $PID; $p.ProcessorAffinity=1; $p.PriorityClass='BelowNormal';
$listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0);
$listener.ExclusiveAddressUse=$true; $listener.Start(1);
try {
    Write-Output ('PORT '+$listener.LocalEndpoint.Port);
    $task=$listener.AcceptTcpClientAsync();
    if (!$task.Wait(30000)) {throw 'accept timeout'};
    $c=$task.Result; $listener.Stop();
    $c.SendTimeout=8000; $c.ReceiveTimeout=8000;
    $io=$c.GetStream(); $ascii=[Text.Encoding]::ASCII;
    function reply([string]$s) { $bytes=$ascii.GetBytes($s); $io.Write($bytes,0,$bytes.Length) };
    $n=0;
"""
CLOSE = r"""
    Write-Output 'DONE';
} finally { if ($c) { $c.Dispose() }; $listener.Stop() }
"""
BINARY = r"""
    $buf=[byte[]]::new(132000);
    do {
        $count=$io.Read($buf,$n,$buf.Length-$n); $n+=$count;
    } while ($count -gt 0 -and $n -lt $buf.Length);
    if ($n -ne 131079 -or $buf[1] -ne 0 -or $buf[4] -ne 26) {throw ('binary length '+$n)};
    $io.Write($buf,0,$n);
"""
TELNET = r"""
    $offer=[byte[]](255,251,3,255,251,1);
    $io.Write($offer,0,$offer.Length);
    reply ('PEER_READY'+[char]13+[char]10);
    $buf=[byte[]]::new(4096);
    do {
        $count=$io.Read($buf,$n,$buf.Length-$n); $n+=$count;
        if (!$count) {throw 'incomplete negotiation'};
        $hex=[BitConverter]::ToString($buf,0,$n);
    } until ($hex.Contains('FF-FD-03') -and $hex.Contains('FF-FD-01') -and
             $ascii.GetString($buf,0,$n).Contains('from-shell'));
    reply ('TELNET_OK'+[char]13+[char]10);
"""
INTERRUPT = r"""
    reply ('INTERRUPT_READY'+[char]10);
    try { $last=$io.ReadByte() } catch [IO.IOException] {
        if ($_.Exception.InnerException.SocketErrorCode -ne 'ConnectionReset') {throw};
        $last=-1;
    };
    if ($last -ne -1) {throw 'unexpected input'};
"""
HTTP = r"""
    $buf=[byte[]]::new(4096);
    $crlf=[string][char]13+[char]10;
    do {
        $count=$io.Read($buf,$n,$buf.Length-$n); $n+=$count;
        if (!$count) {throw 'incomplete request'};
        $text=$ascii.GetString($buf,0,$n);
    } until ($text.Contains($crlf+$crlf));
    if (!$text.StartsWith('GET /fixture HTTP/1.1'+$crlf)) {throw 'unexpected request'};
    $body='skip'+[char]10+'from-loopback'+[char]10;
    reply ('HTTP/1.1 HTTP_STATUS'+$crlf+'Content-Length: '+$body.Length+
           $crlf+'Connection: close'+$crlf+$crlf+$body);
"""


@contextmanager
def peer(connect, body):
    script = ' '.join(line.strip() for line in (OPEN + body + CLOSE).splitlines())
    command = f'powershell.exe -NoProfile -NonInteractive -Command "{script}"'
    proc = subprocess.Popen([connect, command], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True)
    try:
        if not select.select([proc.stdout], [], [], 60)[0]:
            raise RuntimeError('Peer startup timed out')
        line = proc.stdout.readline().strip()
        match = re.fullmatch(r'PORT ([0-9]+)', line)
        if not match or not 1024 <= int(match[1]) <= 65535:
            raise RuntimeError(f'Bad loopback fixture response {line!r}')
        yield match[1]
        result = proc.communicate(timeout=15)[0].strip()
        if proc.returncode or result != 'DONE':
            raise RuntimeError(f'Loopback fixture failed {proc.returncode} {result!r}')
    finally:
        # Only this local SSH child belongs to the fixture.
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        proc.stdout.close()


def telnet_checks(tty, connect, status, direct, piped, broken):
    for tail, expected in (('', direct), (' | cat', piped)):
        with peer(connect, TELNET) as port:
            tty.send(f'telnet 127.0.0.1 {port}{tail}; {status}')
            # A buffered banner arriving only at EOF is not an interactive session.
            first = tty.read_until(rb'PEER_READY|EOF on read from foreign host|NS_READY_[0-9]+>')
            if not first.endswith('PEER_READY'):
                raise RuntimeError(f'Telnet closed before its banner {first[-240:]!r}')
            tty.send('from-shell')
            session = tty.read_until(rb'NS_READY_[0-9]+>')
        if 'TELNET_OK' not in session or expected not in session:
            raise RuntimeError(f'Unexpected Telnet session {session[-320:]!r}')
    # Head consumes only the flushed connection line. More than a pipe's
    # capacity ensures the producer observes the closed reader.
    with peer(connect, "reply ('x'*32768);") as port:
        session = tty.command(f'telnet 127.0.0.1 {port} | head -n 1; {status}')
    if 'Connected to 127.0.0.1' not in session or broken not in session:
        raise RuntimeError(f'Expected a broken output pipe {session[-320:]!r}')
    print('PASS Telnet negotiation, terminal input, Native cat and a closed reader', flush=True)


def curl_checks(tty, connect, status, ok, fail):
    for response, expected in (('200 OK', ok), ('404 Not Found', fail)):
        with peer(connect, HTTP.replace('HTTP_STATUS', response)) as port:
            url = f'http://127.0.0.1:{port}/fixture'
            curl = f"curl -q -fsS --proto =http --noproxy '*' --max-time 15 {url}"
            tty.command(f'{curl} 2>errors | cat | grep loopback; {status}', expected)
    print('PASS Windows curl through Native cat and grep, HTTP 200 and 404', flush=True)


def exercise(tty, connect):
    tty.read_until(terminal.PROMPT, 35)
    ready = tty.command("function fish_prompt; printf 'NS_READY_%s>' $fish_pid; end")
    pid = re.search(r'NS_READY_(\d+)>', ready)[1]
    tty.command("status is-interactive; echo ACTIVE=$status VERSION=$version", r'ACTIVE=0 VERSION=4\.9\.3')
    tty.command('command -s nc; command -s telnet', r'\n/bin/nc\n/bin/telnet\n')
    tty.command("nc -l invalid 2>/dev/null; echo REFUSED=$status", r'\nREFUSED=1\n')
    tty.command("telnet -a 2>/dev/null; echo REFUSED=$status", r'\nREFUSED=1\n')
    print('PASS client discovery and disabled server and autologin options', flush=True)
    tty.command(r"printf 'A\x00\r\n\x1aZ' >? data; string repeat -n 131072 x >>data; wc -c <data",
                r'\n131079\n')
    with peer(connect, BINARY) as port:
        tty.command(f'cat data | nc 127.0.0.1 {port} | cmp - data; echo DATA=$pipestatus',
                    r'DATA=0 DATA=0 DATA=0')
    print('PASS Native cat through nc and Native cmp, binary echo and half-close', flush=True)
    telnet_checks(tty, connect, 'echo TEL=$pipestatus',
                  '\nTEL=0\n', '\nTEL=0 TEL=0\n', '\nTEL=1 TEL=0\n')
    curl_checks(tty, connect, 'echo HTTP=$pipestatus',
                r'\nfrom-loopback\nHTTP=0 HTTP=0 HTTP=0\n', r'\nHTTP=22 HTTP=0 HTTP=1\n')
    tty.command('test -s errors; echo DIAG=$status', r'\nDIAG=0\n')
    with peer(connect, INTERRUPT) as port:
        tty.send(f'nc 127.0.0.1 {port} | cat')
        tty.read_until(rb'INTERRUPT_READY')
        os.write(tty.fd, b'\x03')
        tty.read_until(rb'NS_READY_[0-9]+>')
        tty.command('echo STOP=$pipestatus', r'\nSTOP=130 STOP=130\n')
    tty.command('command rm data errors; echo CLEAN=$status PID=$fish_pid', 'CLEAN=0 PID=' + pid)
    tty.exit(37, marker=rb'NS_EXIT_37')
    print('PASS Ctrl+C stops nc and cat, closes the connection and preserves Fish')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('launcher')
    parser.add_argument('--observer', required=True, help='Existing SSH command for the same Windows account')
    args = parser.parse_args()
    session = terminal.Terminal(args.launcher)
    try:
        exercise(session, args.observer)
    finally:
        session.close()
