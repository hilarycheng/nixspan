/* E: never reuse an EA result across metadata calls. An absent EA permits
   legacy detection. An explicit zero must override a valid shebang. */
enum { EA_ABSENT=2 };
API NtQueryEaFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,BOOLEAN,PVOID,ULONG,PULONG,BOOLEAN);
API NtSetEaFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG);
static int ea_mode(HANDLE h)
{
    _Alignas(4) BYTE key[18]={0,0,0,0,12};
    _Alignas(4) BYTE result[128]={0};
    memcpy(key+5,"NIXSPAN.MODE",13);
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtQueryEaFile(h,&io,result,sizeof result,TRUE,key,sizeof key,NULL,TRUE);
    if((ULONG)s==0xc0000052 || (ULONG)s==0x80000015) return EA_ABSENT;
    if(s) return -1;
    if(!result[6] && !result[7]) return EA_ABSENT;
    if(io.Information<22 || result[5]!=12 || result[6]!=1 || result[7] ||
       result[21]>1) return -1;
    return result[21];
}
