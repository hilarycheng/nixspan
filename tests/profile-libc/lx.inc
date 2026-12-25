/* FileStatLxInformation, Windows 10 1803+. Keep the class 68 prefix. */
typedef struct {
    LONGLONG id,created,accessed,written,changed,allocated,size;
    ULONG attrs,tag,links,access;
    ULONG flags,uid,gid,mode,major,minor;
} FileStat;
_Static_assert(sizeof(FileStat)==96,"FILE_STAT_LX_INFORMATION");
enum { LX_HAS_MODE=4, LX_REG=0100000 };

static int lx_query(HANDLE h,FileStat *d)
{
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtQueryInformationFile(h,&io,d,sizeof *d,(FILE_INFORMATION_CLASS)70);
    return !s && io.Information==sizeof *d;
}

static int lx_valid(const FileStat *d)
{
    return (d->flags&LX_HAS_MODE) && (d->mode&0170000)==LX_REG;
}

/* Only candidate selection and execution consult the old experimental EA.
   Absence of both permits the legacy interpreter check at spawn. */
static int lx_candidate(HANDLE h)
{
    FileStat d;
    if(!lx_query(h,&d)) return -1;
    if(!(d.flags&LX_HAS_MODE)) return ea_mode(h);
    return lx_valid(&d) && (d.mode&0100);
}
