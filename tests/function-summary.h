#pragma once
#include <dbghelp.h>

static int function_results(const PhaseReport *report)
{
    WCHAR path[MAX_PATH],symbols[MAX_PATH];
    DWORD n=GetModuleFileNameW(NULL,symbols,MAX_PATH);
    if(!n || n>=MAX_PATH-32 || !wcsrchr(symbols,L'\\')) return 146;
    wcscpy_s(wcsrchr(symbols,L'\\')+1,MAX_PATH-n,L"profile\\symbols");
    HMODULE dll=GetModuleHandleW(L"ntdll.dll");
    DWORD len=GetModuleFileNameW(dll,path,MAX_PATH);
    if(!dll || !len || len>=MAX_PATH) return 147;
    HANDLE self=GetCurrentProcess();
    SymSetOptions(SYMOPT_EXACT_SYMBOLS|SYMOPT_FAIL_CRITICAL_ERRORS|SYMOPT_NO_PROMPTS|SYMOPT_IGNORE_NT_SYMPATH);
    if(!SymInitializeW(self,symbols,FALSE)) return 148;
    DWORD64 base=SymLoadModuleExW(self,NULL,path,NULL,(DWORD64)dll,0,NULL,0);
    IMAGEHLP_MODULE64 module={0};
    module.SizeOfStruct=sizeof(module);
    int matched=base && SymGetModuleInfo64(self,base,&module) &&
                module.SymType==SymPdb && !module.PdbUnmatched;
    fprintf(stderr,"ntdll PDB matched=%d\n",matched);
    puts("sample,target_ns,offset_ns,pause_ns,image,rva,symbol,displacement,control_ns,observed_ns");
    for(int i=0;i<SAMPLES;++i){
        const ScheduleSample *s=&report->scheduling[i];
        if(!memchr(s->image,0,sizeof(s->image)) || report->rows[1][i].previous_count!=1 ||
           report->rows[0][i].previous_count!=1){SymCleanup(self);return 149;}
        union { SYMBOL_INFO symbol; BYTE bytes[sizeof(SYMBOL_INFO)+MAX_SYM_NAME]; } buffer={0};
        SYMBOL_INFO *sym=&buffer.symbol;
        sym->SizeOfStruct=sizeof(*sym);
        sym->MaxNameLen=MAX_SYM_NAME;
        DWORD64 displacement=0;
        const char *name="unknown";
        if(matched && !_stricmp(s->image,"ntdll.dll") && s->rva<module.ImageSize &&
           SymFromAddr(self,base+s->rva,&displacement,sym) && sym->ModBase==base)
            name=sym->Name;
        printf("%d,%u,%u,%u,%s,%X,%s,%llu,%llu,%llu\n",i+1,s->target_ns,s->offset_ns,
               s->pause_ns,s->image,s->rva,name,displacement,
               after_resume(&report->rows[0][i]),after_resume(&report->rows[1][i]));
    }
    SymCleanup(self);
    return fflush(stdout)?110:0;
}
