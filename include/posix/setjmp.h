#pragma once
#include <signal.h>
/* x64 NTDLL uses the Windows 16-byte aligned, 256-byte jump buffer. */
typedef struct { _Alignas(16) unsigned char state[256]; } jmp_buf[1];
__attribute__((returns_twice)) int _setjmp(jmp_buf,void *);
_Noreturn void longjmp(jmp_buf,int);
#define setjmp(buf) _setjmp((buf),__builtin_frame_address(0))
typedef struct { jmp_buf jump; sigset_t mask; int saved; } sigjmp_buf[1];
#define sigsetjmp(buf,save) ((buf)->saved=((save) && !sigprocmask(SIG_SETMASK,0,&(buf)->mask)),setjmp((buf)->jump))
_Noreturn void siglongjmp(sigjmp_buf,int);
