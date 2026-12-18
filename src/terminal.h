#pragma once
#include <windows.h>
#include <winternl.h>
enum { LINE=4096, CAP=65536, SIGNATURE=0x3348534e };
typedef struct {
    DWORD signature,owner,worker;
    HANDLE request,reply;
    int clone,check,exit_now,status;
    DWORD len,used[2];
    char cwd[LINE],line[LINE],out[2][CAP];
} Terminal;
enum { EMPTY,TRUE_EXE,SEND,RECV,COMMANDS };
extern const char *const names[COMMANDS];
extern Terminal *term;
void serve(void);
int start_image(int index,int endpoint);
void reset_input(void);
int api_test(void);
