"""Exercise the installed console editor in both supported launch paths."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
import time
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from offline import run


def transaction(root):
    run(root, 'pacman -S --noconfirm neovim', b'installing neovim', timeout=180)
    for item in ('bin/nvim.exe', 'bin/nvim.nx.dll', 'ports/nvim.exe', 'lib/nvim/parser/lua.dll'):
        run(root, 'pacman -Qo /' + item, b'owned by neovim')
    run(root, 'nvim --version', b'NVIM v0.12.7', shell='bash')
    run(root, 'pacman -R --noconfirm neovim', b'removing neovim', timeout=180)
    for item in ('bin/nvim.exe', 'bin/nvim.nx.dll', 'ports/nvim.exe', 'ports/win32yank.exe',
                 'share/nvim', 'lib/nvim', 'usr/share/licenses/neovim'):
        if (root / item).exists():
            raise ValueError('Neovim removal left ' + item)


def smoke(root):
    config = root / 'home/.config/nvim'
    config.mkdir()
    init = config / 'init.lua'
    try:
        init.write_bytes(b'vim.g.nixspan_test = "portable"\n')
        with TemporaryDirectory(dir=root / 'tmp', prefix='editor test ') as tmp:
            work = Path(tmp)
            script = work / 'check.lua'
            script.write_bytes(b"""local function check()
  assert(vim.g.nixspan_test == "portable", vim.fn.stdpath("config"))
  assert(jit and jit.version:match("LuaJIT"))
  for _, lang in ipairs({"lua", "c", "markdown", "markdown_inline", "vim", "vimdoc", "query"}) do
    assert(vim.treesitter.language.add(lang))
  end
  local parser = vim.treesitter.get_string_parser("local x = 1", "lua")
  assert(parser:parse()[1]:root():type() == "chunk")
  local cmd = {vim.env.COMSPEC, "/d", "/c", "echo nixspan-job"}
  local result = vim.system(cmd, {text=true}):wait(10000)
  assert(result.code == 0 and result.stdout:match("nixspan%-job"))
  vim.api.nvim_buf_set_lines(0, 0, -1, false, {"nixspan " .. vim.fn.nr2char(0x6e2f)})
  vim.cmd("silent write")
  vim.cmd("enew")
  local job = vim.fn.jobstart(cmd, {term=true})
  assert(job > 0 and vim.fn.jobwait({job}, 10000)[1] == 0)
  assert(vim.bo.buftype == "terminal")
end
local ok, err = pcall(check)
if not ok then
  vim.api.nvim_err_writeln(tostring(err))
  vim.cmd("cquit 1")
end
vim.cmd("qa!")
""")
            for shell in ('fish', 'bash'):
                run(root, 'nvim --version', b'NVIM v0.12.7', shell=shell)
                output = work / (shell + ' file.txt')
                cmd = (f'nvim --headless -n -i NONE "/tmp/{work.name}/{output.name}" '
                       f'-c "luafile check.lua"')
                run(root, f'cd "/tmp/{work.name}" && {cmd}', shell=shell, timeout=45)
                if output.read_text(encoding='utf8').strip() != 'nixspan \u6e2f':
                    raise ValueError(output)
    finally:
        init.unlink(missing_ok=True)
        config.rmdir()


def interactive(root, shell):
    from interrupt import K, Terminal
    with TemporaryDirectory(dir=root / 'tmp', prefix='nv term ') as work:
        here = Path(work)
        target = here / 'test file.txt'
        target.write_bytes(b'NV-START\n')
        term = Terminal(root, here, shell)
        with term.stack:
            term.send("nvim -u NONE -n -i NONE 'test file.txt'")
            term.until(b'NV-START', 20)
            term.resize(94, 26)
            time.sleep(.35)
            term.write('Go\u9999\u6e2f'.encode() + b'\x1b')
            time.sleep(.2)
            term.write(b':set ff=unix\r:wq\r')
            term.until(term.prompt, 10)
            assert target.read_bytes() == 'NV-START\n\u9999\u6e2f\n'.encode()
            term.send('echo DONE-STATUS-$status' if shell == 'fish' else 'echo DONE-STATUS-$?')
            term.until(b'DONE-STATUS-0')
            term.send('exit 0')
            assert K.WaitForSingleObject(term.process, 6000) == 0


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a fresh isolated installation under build')
    smoke(root)
    for shell in ('fish', 'bash'):
        interactive(root, shell)
