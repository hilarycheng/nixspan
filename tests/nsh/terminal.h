#pragma once
#include <windows.h>
#include <winternl.h>
#include "tty.h"
enum { LINE=4096, CAP=65536, SIGNATURE=0x3648534e };
typedef struct {
    DWORD signature,owner,worker;
    HANDLE request,reply;
    TtyPort tty;
    int clone,check,exit_now,status;
    DWORD len,used[2];
    char cwd[LINE],search[LINE],line[LINE],out[2][CAP];
} Terminal;
enum { EMPTY,TRUE_EXE,SEND,RECV,COMMANDS };
extern const char *const names[COMMANDS];
extern Terminal *term;
static inline int tty_prefix(const char *s)
{
    const char *prefix="tty-run";
    while(*s==' ' || *s=='\t') ++s;
    while(*prefix && *s==*prefix){++s;++prefix;}
    return !*prefix && (*s==' ' || *s=='\t');
}
void serve(void);
int start_image(int index,int endpoint);
int api_test(void);
