#pragma once
#include <windows.h>

/* One foreground client. Never share the shell's command section with it. */
enum { TTY_INTERRUPTED=-2, TTY_MAGIC=0x3159544e, TTY_CAP=4096, TTY_READ=1, TTY_OUT, TTY_ERR, TTY_SIZE, TTY_GET, TTY_RAW, TTY_LINE };
typedef struct {
    ULONG magic,parent;
    HANDLE section,request,reply;
} TtyPort;
typedef struct {
    ULONG op,count,rows,cols;
    LONG result;
    char bytes[TTY_CAP];
    ULONG raw;
} TtyMessage;
