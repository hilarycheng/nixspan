#pragma once
#include "tty.h"
#include "core/mount.h"
#include "core/client-port.h"
#ifdef NX_PROMPT_TIMING
#define NS_TRACE_VERSION 2
#else
#define NS_TRACE_VERSION 1
#endif

/* Win32 -> Native, independent of Native fork/exec. One private mailbox and
   allow-listed set of non-inheritable duplicates per suspended child. */
enum {
    NS_LAUNCH=0x314c534e,NS_SHELL=0x3248534e,NS_WARM=0x3357534e,
    NS_CLOSED=0,NS_INPUT,NS_OUTPUT,NS_ERROR,NS_READER,NS_WRITER,
    NS_READ_FILE,NS_WRITE_FILE,NS_APPEND_FILE,
    NS_STREAM_IN,NS_STREAM_OUT,NS_STREAM_ERR,
    NS_NAME=160,NS_SHARED_GATE=0x5347574e
};
typedef struct {
    ULONG magic,parent;
    WCHAR name[NS_NAME];
#ifdef NX_LIFE_TRACE
    ULONG trace_version;
#endif
} LaunchTicket;
/* Only the optional shell gets this extended process parameter. The
   terminal section is shared with ordinary commands and must stay keyless. */
typedef struct {
    LaunchTicket shell;
    ClientKey clients;
} ClientTicket;
typedef struct {
    ULONG magic,parent,child;
    ULONG kind[3];
    HANDLE stdio[3];
    TtyPort tty;
    HANDLE interrupt,read_ready;
} LaunchOffer;
typedef struct {
    ULONG magic,parent,child;
    HANDLE ready,release;
} WarmGate;
typedef struct {
    TtyMessage message;
    union { LaunchOffer offer; WarmGate gate; };
    NsMounts mounts;
} LaunchMailbox;
