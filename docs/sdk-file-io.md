# SDK file mappings and record locks

The Native x64 SDK uses the open file handle for both operations.
It never reopens a path to acquire more rights.

## Memory mappings

`mmap` accepts private and shared mappings. File offsets must be multiples of 4096 bytes.
File mappings cover existing data only. The caller must extend the file before mapping it.
Shared writes require a read/write descriptor without append mode.
Private writes use copy-on-write pages. The SDK rejects executable pages and fixed addresses.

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
An unlock may cover several complete records.
The SDK rejects partial splits and overlapping replacements with `ENOTSUP`.
Conversions work on one exact record.

The SDK reserves the upper half of the signed offset space for coordination.
One byte serializes lock changes. Shared locks also cover a corresponding high interval.
This lets a reader test for other Nixspan readers while keeping its data locked.
The query cannot identify unrelated Win32 readers when the caller holds that same read lock.
Actual acquisition still checks the original file bytes.
Conversions are serialized among participating Nixspan processes.
External programs do not participate in the conversion protocol.

The SDK reports the tested interval and `l_pid = -1` for a conflict.
It does not enumerate other processes. A free interval returns `F_UNLCK`.
The SDK uses a separate byte for `flock`.
