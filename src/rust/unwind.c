/* Rust's Unix backtrace reader on x64 Native images. The target uses
   panic=abort. Walk Windows unwind tables without installing handlers or
   attempting to unwind an exception through a Rust frame. */
#include "core/nt-process.h"
#include <stdint.h>

typedef struct {
    CONTEXT regs;
    DWORD64 base,start,cfa;
} Frame;

enum { URC_FATAL_PHASE1_ERROR=3, URC_END_OF_STACK=5 };

uintptr_t _Unwind_GetIP(Frame *f){return f->regs.Rip;}
uintptr_t _Unwind_GetCFA(Frame *f){return f->cfa;}
uintptr_t _Unwind_GetIPInfo(Frame *f,int *before)
{
    *before=0; /* return address */
    return f->regs.Rip;
}
uintptr_t _Unwind_GetRegionStart(Frame *f){return f->start;}
uintptr_t _Unwind_GetTextRelBase(Frame *f){return f->base;}
uintptr_t _Unwind_GetDataRelBase(Frame *f){return f->base;}

/* PE unwind records contain no DWARF language-specific data area.
   Personality accessors operate only on the private context snapshot. */
void *_Unwind_GetLanguageSpecificData(Frame *f){(void)f;return NULL;}
void _Unwind_SetIP(Frame *f,uintptr_t ip){f->regs.Rip=ip;}
void _Unwind_SetGR(Frame *f,int index,uintptr_t value)
{
    /* AMD64 DWARF register order. */
    DWORD64 *gpr[]={&f->regs.Rax,&f->regs.Rdx,&f->regs.Rcx,&f->regs.Rbx,
                    &f->regs.Rsi,&f->regs.Rdi,&f->regs.Rbp,&f->regs.Rsp,
                    &f->regs.R8,&f->regs.R9,&f->regs.R10,&f->regs.R11,
                    &f->regs.R12,&f->regs.R13,&f->regs.R14,&f->regs.R15};
    if((unsigned)index<ARRAYSIZE(gpr)) *gpr[index]=value;
}

void *_Unwind_FindEnclosingFunction(void *ip)
{
    DWORD64 base;
    PRUNTIME_FUNCTION fn=RtlLookupFunctionEntry((DWORD64)ip,&base,NULL);
    return fn?(void *)(base+fn->BeginAddress):ip;
}

int _Unwind_Backtrace(int (*visit)(Frame *,void *),void *arg)
{
    Frame f;
    NT_TIB *tib=(NT_TIB *)NtCurrentTeb();
    DWORD64 lo=(DWORD64)tib->StackLimit,hi=(DWORD64)tib->StackBase;
    RtlCaptureContext(&f.regs);
    for(unsigned depth=0;depth<4096 && f.regs.Rip;depth++){
        DWORD64 sp=f.regs.Rsp,pc=f.regs.Rip;
        if(sp<lo || sp>hi-sizeof(DWORD64) || (sp&7)) break;
        f.base=0;
        PRUNTIME_FUNCTION fn=RtlLookupFunctionEntry(pc,&f.base,NULL);
        f.start=fn?f.base+fn->BeginAddress:pc;
        f.cfa=sp;
        if(depth && visit(&f,arg)) return URC_FATAL_PHASE1_ERROR;
        if(fn){
            PVOID handler;
            DWORD64 frame;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER,f.base,pc,fn,&f.regs,&handler,&frame,NULL);
        }else{
            /* Leaf functions have no unwind record or stack allocation. */
            f.regs.Rip=*(const DWORD64 *)sp;
            f.regs.Rsp+=sizeof(DWORD64);
        }
        if(f.regs.Rsp<=sp) break;
    }
    return URC_END_OF_STACK;
}
