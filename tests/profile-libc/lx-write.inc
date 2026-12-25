/* The value is an unaligned little-endian ULONG. Only update $LXMOD.
   A zero length removes a newly created EA on rollback. */
static int lx_write(HANDLE h,ULONG mode,int present)
{
    _Alignas(4) BYTE ea[19]={0,0,0,0,0,6,0,0};
    memcpy(ea+8,"$LXMOD",7);
    if(present){
        ea[6]=4;
        memcpy(ea+15,&mode,4);
    }
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtSetEaFile(h,&io,ea,present?19:15);
    return s?error(s):0;
}
