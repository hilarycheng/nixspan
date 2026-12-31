#pragma once
#include <windows.h>

/* One foreground session. Never share the shell's command section with it. */
enum { TTY_INTERRUPTED=-2, TTY_PENDING=-3, TTY_BUSY=-4,
       TTY_MAGIC=0x3359544e, TTY_CAP=4096, TTY_READ=1, TTY_OUT, TTY_ERR, TTY_SIZE, TTY_GET, TTY_RAW, TTY_LINE, TTY_POLL,
       TTY_STREAM_READ, TTY_STREAM_OUT, TTY_STREAM_ERR, TTY_STREAM_POLL, TTY_COLLECT, TTY_NOECHO, TTY_FLUSH, TTY_TEMP_RAW };
typedef struct {
    ULONG magic,parent;
    HANDLE section,request,reply,guard,groups;
} TtyPort;
enum { TTY_MEMBERS=16 };
typedef struct { int pid,group,executed; } TtyMember;
typedef struct {
    int leader,foreground,groups_failed;
    TtyMember members[TTY_MEMBERS];
    ULONG op,count,rows,cols;
    LONG result;
    char bytes[TTY_CAP];
    ULONG raw,failed,pos,len;
    char pending[TTY_CAP];
    /* Only the standalone shell controller receives the corresponding event. */
    LONG interrupt_group;
    /* Nested controllers have no access to the outer shell's interrupt
       event. This request occupies the previous mailbox alignment gap. */
    LONG nested_interrupt;
#ifdef NX_LIFE_TRACE
    long long life[10];
#ifdef NX_PROMPT_TIMING
    long long builtin_start,builtin_end;
#endif
#endif
    /* Keep the existing console message offsets. Index by member slot. */
    int sessions[TTY_MEMBERS];
} TtyMessage;
