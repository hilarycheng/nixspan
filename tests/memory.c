#include "phases.h"
#include <psapi.h>

NTSYSAPI NTSTATUS NTAPI NtAllocateVirtualMemory(HANDLE,PVOID *,ULONG_PTR,PSIZE_T,ULONG,ULONG);
NTSYSAPI NTSTATUS NTAPI NtQueryVirtualMemory(HANDLE,PVOID,ULONG,PVOID,SIZE_T,PSIZE_T);

static volatile uint32_t *region;
static unsigned pages,sequence;
static int probe;
enum { STRIDE=PAGE_BYTES/sizeof(uint32_t) };

static uint32_t marker(unsigned page)
{
    return 0x10000000u | (sequence<<18) | page;
}

static int check_pages(uint32_t mask)
{
    for(unsigned i=0;i<pages;++i)
        if(region[i*STRIDE]!=(marker(i)^mask)) return 0;
    return 1;
}

static int check_sharing(unsigned shared)
{
    if(!pages) return 1;
    for(unsigned i=0;i<3;++i){
        PSAPI_WORKING_SET_EX_INFORMATION q={0};
        unsigned index=(pages-1)*i/2;
        if(region[index*STRIDE]!=(marker(index)^(shared?0:0x20000000u))) return 0;
        q.VirtualAddress=(void *)&region[index*STRIDE];
        if(NtQueryVirtualMemory((HANDLE)(LONG_PTR)-1,NULL,4,&q,sizeof(q),NULL)<0 ||
           !q.VirtualAttributes.Valid || q.VirtualAttributes.Shared!=shared) return 0;
    }
    return 1;
}

static int update_pages(uint32_t expected,uint32_t next)
{
    for(unsigned i=0;i<pages;++i){
        uint32_t value=marker(i);
        if(region[i*STRIDE]!=(value^expected)) return 0;
        region[i*STRIDE]=value^next;
    }
    return 1;
}

int memory_write(WriteTimes *writes)
{
    if(probe && !check_sharing(1)) return 1;
    uint64_t a=now_ns();
    if(!update_pages(0,0x40000000u)) return 1;
    uint64_t b=now_ns();
    if(!update_pages(0x40000000u,0x20000000u)) return 1;
    uint64_t c=now_ns();
    if(!a || b<a || c<b || !check_pages(0x20000000u)) return 1;
    if(probe && !check_sharing(0)) return 1;
    writes->first=b-a;
    writes->repeat=c-b;
    return 0;
}

int memory_scale(PhaseReport *report,unsigned level)
{
    if(level>=MEMORY_LEVELS) return 92;
    SIZE_T bytes=(SIZE_T)memory_mib[level]*MIB;
    pages=(unsigned)(bytes/PAGE_BYTES);
    if(bytes){
        PVOID base=NULL;
        SIZE_T size=bytes;
        if(NtAllocateVirtualMemory((HANDLE)(LONG_PTR)-1,&base,0,&size,
                                   MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)<0 ||
           !base || size!=bytes) return 93;
        region=base;
    }
    for(int i=-MEMORY_WARMUP;i<MEMORY_SAMPLES;++i){
        int slot=i<0?0:i;
        for(int j=0;j<2;++j){
            int write_pages=(i+MEMORY_WARMUP+j)%2;
            ++sequence;
            for(unsigned p=0;p<pages;++p) region[p*STRIDE]=marker(p);
            probe=i<0;
            WriteTimes *times=write_pages?&report->writes[slot]:NULL;
            if(times) times->first=times->repeat=0;
            int rc=phase_measure(&report->rows[write_pages][slot],0,times);
            if(rc) return rc;
            if(!check_pages(0)) return 94;
            if(times && pages && (!times->first || !times->repeat)) return 95;
        }
    }
    report->base.complete=MEMORY_SAMPLES;
    return 0;
}
