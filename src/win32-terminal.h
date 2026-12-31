#pragma once
#include "tty.h"

/* Noncanonical VMIN=1, VTIME=0. ReadConsoleW returns as soon as data is
   available. Keep the entire burst in the shared TTY's pending buffer so
   a one-byte read need not make another host round trip for each byte. */
static inline LONG console_raw_input(HANDLE input,volatile TtyMessage *tty)
{
    enum { batch=256 };
    WCHAR units[batch+1];
    DWORD n;
    if(!ReadConsoleW(input,units,batch,&n,NULL) || !n || n>batch) return -1;
    if(IS_HIGH_SURROGATE(units[n-1])){
        DWORD extra;
        if(!ReadConsoleW(input,units+n,1,&extra,NULL) || extra!=1) return -1;
        ++n;
    }
    char bytes[3*(batch+1)];
    int len=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,units,(int)n,bytes,sizeof bytes,NULL,NULL);
    if(!len || len>TTY_CAP) return -1;
    for(int i=0;i<len;i++) tty->bytes[i]=bytes[i];
    return len;
}

/* Raw-mode input only. Leave the queue intact for ReadConsoleW.
   Do not report half a surrogate pair as a readable UTF-8 scalar. */
static inline LONG console_raw_available(HANDLE input)
{
    INPUT_RECORD records[64];
    DWORD n;
    if(!PeekConsoleInputW(input,records,64,&n) || n>64) return -1;
    int high=0;
    for(DWORD i=0;i<n;i++){
        if(records[i].EventType!=KEY_EVENT) continue;
        KEY_EVENT_RECORD *key=&records[i].Event.KeyEvent;
        WCHAR unit=key->uChar.UnicodeChar;
        if(!key->bKeyDown || !unit) continue;
        if(high) return IS_LOW_SURROGATE(unit)?4:-1;
        if(IS_LOW_SURROGATE(unit)) return -1;
        if(!IS_HIGH_SURROGATE(unit)) return unit<0x80?1:unit<0x800?2:3;
        high=1;
    }
    /* An uninspectable queue must not masquerade as a timeout. */
    return n==64?-1:0;
}

static inline LONG console_raw_poll(HANDLE input,ULONG count)
{
    LONG n=console_raw_available(input);
    return count==1 && n>0?1:n;
}
