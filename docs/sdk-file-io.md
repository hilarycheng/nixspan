# SDK file access, mappings and record locks

The Native x64 SDK uses the caller's Windows token. Synthetic POSIX IDs never grant Windows privileges.
The kernel checks the requested access and sharing mode on each open.
The SDK uses the existing handle for mappings, truncation and locks.

## Directory-relative operations

`openat`, `faccessat` and `renameat` accept intermediate `.` components and repeated separators.
The directory handle still identifies the same directory after a rename.
Absolute POSIX paths use mount resolution and ignore the directory descriptor.
Relative names cannot traverse `..` or Windows reparse points through a directory descriptor.
Write checks reject multiply linked files. A sharing denial leaves the file and its name intact.
For descriptor-relative script execution checks, `faccessat` can return `ENOTSUP`.
The SDK never retries these checks against the working directory.

## Memory mappings

`mmap` accepts private and shared mappings. File offsets must be multiples of 4096 bytes.
Shared mappings must fit within the file. Private mappings must start before EOF.
A private window may request up to 4096 extra bytes for unwritten data, including Git pack checksums.
The SDK uses the zero-filled final page when the window fits.
If the window crosses that page, the SDK copies existing bytes into zeroed private memory using `pread`.
Neither path extends the file or changes the descriptor offset.
Shared writes require a read/write descriptor without append mode.
File-backed private writes use copy-on-write pages. The SDK rejects executable pages and fixed addresses.

The SDK maps a Windows section with an aligned offset.
It protects any prefix before the requested offset and tracks only the requested pages.
See the [Windows section view rules](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-zwmapviewofsection).
Only private anonymous mappings support partial unmapping.
Unmap the entire view for file mappings and shared anonymous memory.
Both `MS_SYNC` and `MS_ASYNC` issue a flush for shared files.

## Record locking

Use `F_SETLK`, `F_SETLKW` and `F_GETLK` with regular files.
Each process can hold 128 distinct records. Another acquisition returns `ENOLCK` at capacity.
The last close of an open file description releases its slots.
Duplicates share the description. Independent opens can conflict even within one process.
A forked child has its own record table.

Windows requires [matching ranges for unlocking](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-unlockfileex).
An unlock or replacement can span several grants or split one grant into two retained ranges.
The SDK reserves table space first. A split that exceeds capacity returns `ENOLCK` with the original grant intact.
`F_GETLK` checks gaps and ignores locks held through duplicates of the same open file description.

The SDK reserves the upper half of the signed offset space for coordination.
One byte serializes lock changes. Shared locks also cover a corresponding high interval.
This lets a reader test for other Nixspan readers while keeping its data locked.
The query cannot identify unrelated Win32 readers when the caller holds that same read lock.
Actual acquisition still checks the original file bytes.
Conversions are serialized among participating Nixspan processes.
External programs do not participate in the conversion protocol. Shared tails can stay locked throughout a shared conversion.
An exclusive conversion can have a gap between NT unlock and relock.
On failure the SDK tries to restore the prior grants. An external conflict during restoration returns `EIO`.
After that error the caller must reestablish the affected locks before relying on them.

The SDK reports the tested interval and `l_pid = -1` for a conflict.
It does not enumerate other processes. A free interval returns `F_UNLCK`.
The SDK uses a separate byte for `flock`.
