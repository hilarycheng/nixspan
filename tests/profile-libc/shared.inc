/* G. Session 0 benchmark. Each slot is an advisory negative fingerprint.
   Even a collision or a stale publication must pass live EaSize validation. */
API NtOpenSection(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);
API NtUnmapViewOfSection(HANDLE,PVOID);
typedef struct {
    ULONGLONG epoch;
    ULONGLONG slots[511];
} EaPage;
static EaPage *ea_page;
static int ea_tried;

void rt_ea_release(void)
{
    if(ea_page) NtUnmapViewOfSection((HANDLE)(LONG_PTR)-1,ea_page);
    ea_page=NULL;
}

static EaPage *ea_attach(void)
{
    if(ea_tried) return ea_page;
    ea_tried=1;
    UNICODE_STRING name;
    RtlInitUnicodeString(&name,L"\\BaseNamedObjects\\nixspan-bench-ea-g1");
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.ObjectName=&name};
    HANDLE section;
    if(NtOpenSection(&section,SECTION_MAP_READ|SECTION_MAP_WRITE,&oa)<0) return NULL;
    SIZE_T size=sizeof(EaPage);
    PVOID view=NULL;
    HANDLE self=(HANDLE)(LONG_PTR)-1;
    NTSTATUS s=NtMapViewOfSection(section,self,&view,0,0,NULL,&size,1,0,PAGE_READWRITE);
    NtClose(section);
    if(s<0) return NULL;
    if(size<sizeof(EaPage)){NtUnmapViewOfSection(self,view);return NULL;}
    ea_page=view;
    return ea_page;
}

static int ea_empty(HANDLE h)
{
    IO_STATUS_BLOCK io;
    ULONG bytes=0;
    return !NtQueryInformationFile(h,&io,&bytes,sizeof bytes,(FILE_INFORMATION_CLASS)7)
        && io.Information==sizeof bytes && !bytes;
}

static int ea_cached(HANDLE h,dev_t volume,const FileStat *d)
{
    EaPage *page=ea_attach();
    if(!page) return ea_mode(h);
    ULONGLONG key=((ULONGLONG)d->id*0x9e3779b97f4a7c15ULL) ^ (ULONGLONG)volume ^ (ULONGLONG)d->created;
    ULONGLONG *slot=&page->slots[key%511];
    ULONGLONG tag=(key^__atomic_load_n(&page->epoch,__ATOMIC_ACQUIRE)*2ULL)|1ULL;
    if(__atomic_load_n(slot,__ATOMIC_ACQUIRE)==tag){
        if(ea_empty(h)) return EA_ABSENT;
        __atomic_store_n(slot,0,__ATOMIC_RELEASE);
        return ea_mode(h);
    }
    int bit=ea_mode(h);
    if(bit==EA_ABSENT) __atomic_store_n(slot,tag,__ATOMIC_RELEASE);
    return bit;
}
