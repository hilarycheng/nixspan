"""Read private bytes and open handles from the Windows test installation."""
import ctypes as c
from pathlib import Path

from interrupt import K
from rules import require


def pool_counters(state):
    """Sample the whole idle pool and its long-lived host from one status reply."""
    total = state['private_kib'], state['handles']
    host = state['host_private_kib'], state['host_handles']
    require(all(0 < part <= whole for part, whole in zip(host, total)), state)
    return total, host


def find_process(term, image):
    # The Zsh launcher is Bash. Sample the actual installed shell process.
    pids = (c.c_uint32 * 16384)()
    size = c.c_uint32()
    require(K.K32EnumProcesses(pids, c.sizeof(pids), c.byref(size)) and size.value < c.sizeof(pids),
            'Cannot enumerate shell processes')
    expected = term.root / 'bin' / (image + '.exe')
    K.OpenProcess.restype = c.c_void_p
    matches = []
    for pid in pids[:size.value // 4]:
        handle = c.c_void_p(K.OpenProcess(0x101000 if image == "nxpool" else 0x100410, False, pid))
        if not handle.value:
            continue
        name = c.create_unicode_buffer(32768)
        length = c.c_uint32(len(name))
        if K.QueryFullProcessImageNameW(handle, 0, name, c.byref(length)) and Path(name.value) == expected:
            term.stack.callback(K.CloseHandle, handle)
            matches.append(handle)
        else:
            K.CloseHandle(handle)
    require(len(matches) == 1, f'Expected one active {expected}, found {len(matches)}')
    return matches[0]


def counters(handle):
    # PROCESS_MEMORY_COUNTERS_EX contains two DWORDs and nine SIZE_T fields.
    counters = (c.c_size_t * 10)()
    counters[0] = c.sizeof(counters)
    handles = c.c_uint32()
    require(K.K32GetProcessMemoryInfo(handle, counters, c.sizeof(counters))
            and K.GetProcessHandleCount(handle, c.byref(handles)), 'Shell process unavailable')
    return counters[-1] // 1024, handles.value
