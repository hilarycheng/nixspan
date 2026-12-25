/* Private benchmark only. No handles or heap objects survive a scan. */
API NtQueryEaFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,BOOLEAN,PVOID,ULONG,PULONG,BOOLEAN);
API NtSetEaFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG);
static int ea_mode(HANDLE h)
{
    _Alignas(4) BYTE key[18]={0,0,0,0,12};
    _Alignas(4) BYTE result[128]={0};
    memcpy(key+5,"NIXSPAN.MODE",13);
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtQueryEaFile(h,&io,result,sizeof result,TRUE,key,sizeof key,NULL,TRUE);
    if((ULONG)s==0xc0000052 || (ULONG)s==0x80000015) return 0;
    if(s) return error(s);
    if(!result[6] && !result[7]) return 0;
    if(io.Information<22 || result[5]!=12 || result[6]!=1 || result[7] ||
       result[21]>1) return fail(EIO);
    return result[21];
}

static int ea_write(HANDLE h,int bit)
{
    _Alignas(4) BYTE ea[22]={0,0,0,0,0,12,1,0};
    memcpy(ea+8,"NIXSPAN.MODE",13);
    ea[21]=(BYTE)bit;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtSetEaFile(h,&io,ea,sizeof ea);
    return s?error(s):0;
}

static struct {
    int anchor;
    ULONG count;
    LONGLONG id[128],change[128],birth[128];
} hints;

static void ea_scan(OBJECT_ATTRIBUTES *oa)
{
    UNICODE_STRING parent=*oa->ObjectName;
    ULONG n=parent.Length/2;
    while(n && parent.Buffer[n-1]!='\\') n--;
    parent.Length=parent.MaximumLength=(USHORT)(n?2*(n-1):0);
    OBJECT_ATTRIBUTES dir=*oa;
    dir.ObjectName=&parent;
    HANDLE h;
    IO_STATUS_BLOCK io;
    if(NtOpenFile(&h,FILE_LIST_DIRECTORY|SYNCHRONIZE,&dir,&io,7,
                  FILE_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT)!=0) return;
    _Alignas(8) BYTE page[16384];
    NTSTATUS s=NtQueryDirectoryFile(h,NULL,NULL,NULL,&io,page,sizeof page,
                                    (FILE_INFORMATION_CLASS)37,FALSE,NULL,TRUE);
    NtClose(h);
    if(s || io.Information>sizeof page) return;
    for(size_t at=0;at+sizeof(DirectoryRecord)<=io.Information && hints.count<128;){
        DirectoryRecord *r=(DirectoryRecord *)(page+at);
        if(!r->ea && r->id && !(r->attrs&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))){
            ULONG i=hints.count++;
            hints.id[i]=r->id;
            hints.change[i]=r->times[3];
            hints.birth[i]=r->times[0];
        }
        if(r->next<sizeof *r || (r->next&7)) break;
        at+=r->next;
    }
}

static int ea_absent(OBJECT_ATTRIBUTES *oa,const FileStat *d)
{
    /* Bound work to one directory page per lookup miss, with a small scan
       budget per process. Stale hints cannot grant execute permission. */
    static unsigned scans;
    if(hints.anchor!=active){hints.anchor=active;hints.count=0;}
    for(int pass=0;pass<2;pass++){
        for(ULONG i=0;i<hints.count;i++)
            if(hints.id[i]==d->id && hints.change[i]==d->changed &&
               hints.birth[i]==d->created) return 1;
        if(pass || scans>=8 || hints.count==128) break;
        scans++;
        ea_scan(oa);
    }
    return 0;
}
