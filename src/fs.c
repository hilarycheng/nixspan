#include "internal.h"
#include "core/file-mode.h"
#include "core/mount.h"
#include "core/fs-workspace.h"
#ifndef NIXSPAN_HOSTED_FILES
#include "core/tool-pair.h"
#endif

static FsWorkspace *fs_workspace(void)
{
    static FsWorkspace main;
#ifndef NIXSPAN_HOSTED_FILES
    FsWorkspace *local=rt_thread_fs();
    if(local) return local;
#endif
    return &main;
}

extern NsMounts rt_mounts;
extern HANDLE rt_anchors[NS_ANCHORS];
#include <winioctl.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/random.h>
#include <stdint.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>

NTSYSAPI ULONG NTAPI RtlGetCurrentDirectory_U(ULONG,PWSTR);
API RtlUTF8ToUnicodeN(PWSTR,ULONG,PULONG,const char *,ULONG);
API RtlUnicodeToUTF8N(char *,ULONG,PULONG,PCWSTR,ULONG);
API NtFsControlFile(HANDLE,HANDLE,PIO_APC_ROUTINE,PVOID,PIO_STATUS_BLOCK,ULONG,PVOID,ULONG,PVOID,ULONG);
API NtQueryInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);
API NtQueryInformationByName(POBJECT_ATTRIBUTES,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);
API NtSetInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);

enum { CAP=RT_PATH_UNITS };
NTSYSAPI VOID NTAPI RtlAcquireSRWLockExclusive(PSRWLOCK);
NTSYSAPI VOID NTAPI RtlReleaseSRWLockExclusive(PSRWLOCK);
static SRWLOCK cwd_lock;
static WCHAR cwd[CAP],initial[CAP];
static size_t used;
static size_t initial_len;
static int location;
static int prefix_only;
static mode_t creation_mask=0077;

mode_t umask(mode_t mask)
{
    mode_t previous=creation_mask;
    creation_mask=mask&0777;
    return previous;
}

/* The single-user mode model can represent a masked owner write bit on
   new files. Windows still inherits the directory ACL. FILE_OPEN_IF leaves
   attributes alone when the file already exists. */
static ULONG creation_attributes(ULONG how,ULONG options)
{
    if(how!=FILE_OPEN && (options&FILE_NON_DIRECTORY_FILE) && (creation_mask&S_IWUSR))
        return FILE_ATTRIBUTE_READONLY;
    return FILE_ATTRIBUTE_NORMAL;
}

static void copy_units(volatile WCHAR *dst,const WCHAR *src,size_t n)
{
    for(size_t j=0;j<n;j++) dst[j]=src[j];
}

/* Windows preserves the spelling of the inherited drive. Match absolute
   /c/... paths without case-folding any component of the confined root. */
static WCHAR drive_letter(WCHAR c)
{
    if(c>='a' && c<='z') return (WCHAR)(c-'a'+'A');
    return c>='A' && c<='Z'?c:0;
}

/* Drive handles are local and lazy. They never consume a session mount
   or change the worker protocol. Standalone SDK programs remain confined. */
static int physical_anchor(const WCHAR *name)
{
    int length;
    int index=ns_find(&rt_mounts,name,1,&length);
    if(index>=0){
        const WCHAR *key=rt_mounts.entry[index].key;
        /* A worker may receive its cwd as a /c/... identity mapping. */
        if(!key[1] || key[2]!='/') return index+1;
    }
    return rt_mounts.count && drive_letter(name[0]) ?
        NS_DRIVE_FIRST+drive_letter(name[0])-'A':0;
}

static int init_dir_from(ULONG n);

#ifndef NIXSPAN_HOSTED_FILES
int rt_bind_cwd(const WCHAR *s)
{
    if(used) return -1;
    size_t n=0;
    while(n<NS_BASE && s[n]) n++;
    if(!n || n>=NS_BASE) return -1;
    copy_units(cwd,s,n+1);
    return init_dir_from((ULONG)n*2);
}
#endif

static int init_dir(void)
{
    /* Capture the path and its mount together. A background lookup must
       never see chdir publish an empty path or part of the next path. */
    FsWorkspace *fs=fs_workspace();
    RtlAcquireSRWLockExclusive(&cwd_lock);
    int rc=used?0:init_dir_from(RtlGetCurrentDirectory_U(sizeof cwd,cwd));
    if(!rc){
        copy_units(fs->cwd,cwd,used+1);
        fs->cwd_len=used;
        fs->cwd_anchor=location;
    }
    RtlReleaseSRWLockExclusive(&cwd_lock);
    return rc;
}

static int init_dir_from(ULONG n)
{
    FsWorkspace *fs=fs_workspace();
    WCHAR *root=fs->root;
    if(n<6 || n>=sizeof cwd || (n&1) || cwd[1]!=':' || cwd[2]!='\\') return fail(EIO);
    cwd[0]=drive_letter(cwd[0]);
    if(!cwd[0]) return fail(EIO);
    if(n/2>CAP-6) return fail(ENAMETOOLONG);
    used=n/2;
    while(used>3 && cwd[used-1]=='\\') --used;
    root[0]='\\';root[1]='?';root[2]='?';root[3]='\\';
    fs->rootlen=used+4;
    copy_units(root+4,cwd,used);
    root[fs->rootlen]=0;
    UNICODE_STRING u;
    RtlInitUnicodeString(&u,root);
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    oa.ObjectName=&u;
    IO_STATUS_BLOCK io;
    if(NtOpenFile(&fs->rt_root,FILE_TRAVERSE|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&oa,&io,
        FILE_SHARE_READ|FILE_SHARE_WRITE,FILE_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT)<0){
        used=0;
        return fail(EACCES);
    }
    rt_anchors[0]=fs->rt_root;
    initial_len=fs->rootlen;
    copy_units(initial,root,fs->rootlen+1);
    location=physical_anchor(cwd);
    return 0;
}

static int select_anchor(int slot)
{
    FsWorkspace *fs=fs_workspace();
    if(prefix_only && slot!=1) return fail(EACCES);
    if(fs->active==slot && fs->rootlen) return 0;
    if(!fs->rootlen) copy_units(fs->root,L"\\??\\",4);
    if(!slot){
        fs->rootlen=initial_len;
        copy_units(fs->root,initial,fs->rootlen+1);
    }else{
        WCHAR drive[4]={0,':','\\',0};
        if(slot>=NS_DRIVE_FIRST) drive[0]=(WCHAR)('A'+slot-NS_DRIVE_FIRST);
        const WCHAR *base=drive[0]?drive:rt_mounts.entry[slot-1].base;
        size_t n=0;
        while(base[n]) n++;
        if(!InterlockedCompareExchangePointer(&rt_anchors[slot],NULL,NULL)){
            UNICODE_STRING u;
            WCHAR nt[NS_BASE+4];
            copy_units(nt,L"\\??\\",4);
            copy_units(nt+4,base,n+1);
            RtlInitUnicodeString(&u,nt);
            OBJECT_ATTRIBUTES oa={0};
            oa.Length=sizeof oa;
            oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
            oa.ObjectName=&u;
            IO_STATUS_BLOCK io;
            HANDLE h;
            if(NtOpenFile(&h,FILE_TRAVERSE|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&oa,&io,
                FILE_SHARE_READ|FILE_SHARE_WRITE,FILE_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT)<0)
                return fail(EACCES);
            if(InterlockedCompareExchangePointer(&rt_anchors[slot],h,NULL)) NtClose(h);
        }
        fs->rootlen=n+4;
        copy_units(fs->root+4,base,n+1);
    }
    fs->active=slot;
    fs->rt_root=rt_anchors[slot];
    return 0;
}

int nixspan_cwd_is_root(void)
{
    FsWorkspace *fs=fs_workspace();
    if(init_dir()) return -1;
    if(select_anchor(fs->cwd_anchor)) return -1;
    return fs->cwd_len+4==fs->rootlen;
}

static char *display_path(char *buf,size_t size,const WCHAR *full,size_t length,int mount)
{
    FsWorkspace *fs=fs_workspace();
    if(buf && !size){fail(EINVAL);return NULL;}
    /* A UTF-16 code unit takes at most three UTF-8 bytes. init_dir and
       resolve bound length by CAP, including for the allocation extension. */
    int allocate=!buf;
    const WCHAR *display=full;
    size_t count=length;
    if(mount && mount<NS_DRIVE_FIRST){
        const NsMount *m=&rt_mounts.entry[mount-1];
        size_t i=0,j=0;
        while(m->base[i]) i++;
        while(m->key[j]) j++;
        if(i>length || length-i+j>=CAP){fail(ENAMETOOLONG);return NULL;}
        if(j==1 && length>i) j=0;
        copy_units(fs->logical,m->key,j);
        copy_units(fs->logical+j,full+i,length-i);
        display=fs->logical;
        count=length-i+j;
    }
    if(allocate && !size) size=3*count+1;
    if(size<=count){fail(ERANGE);return NULL;}
    if(allocate){
        buf=malloc(size);
        if(!buf){fail(ENOMEM);return NULL;}
    }
    ULONG bytes;
    if(RtlUnicodeToUTF8N(buf,(ULONG)min(size-1,MAXLONG),&bytes,display,(ULONG)count*2)!=0){
        if(allocate) free(buf);
        fail(ERANGE);
        return NULL;
    }
    for(ULONG i=0;i<bytes;i++) if(buf[i]=='\\') buf[i]='/';
    if(!mount || mount>=NS_DRIVE_FIRST){
        buf[1]=(char)(buf[0]|32);
        buf[0]='/';
    }
    buf[bytes]=0;
    return buf;
}

char *getcwd(char *buf,size_t size)
{
    if(init_dir()) return NULL;
    FsWorkspace *fs=fs_workspace();
    return display_path(buf,size,fs->cwd,fs->cwd_len,fs->cwd_anchor);
}

static int reserved(const WCHAR *s,size_t n)
{
    size_t k=0;
    while(k<n && s[k]!='.') ++k;
    while(k && s[k-1]==' ') --k;
    if(k!=3 && k!=4) return 0;
    ULONG word=((s[0]|32u)<<16)|((s[1]|32u)<<8)|(s[2]|32u);
    if(k==3) return word==0x636f6e || word==0x6e756c || word==0x70726e || word==0x617578;
    return (word==0x636f6d || word==0x6c7074) &&
        ((s[3]>='0' && s[3]<='9') || s[3]==0xb9 || s[3]==0xb2 || s[3]==0xb3);
}

static int error(NTSTATUS s);

static int check_parent(size_t len)
{
    FsWorkspace *fs=fs_workspace();
    WCHAR *path=fs->path;
    if(len<fs->rootlen || (fs->rootlen>7 && len>fs->rootlen && path[fs->rootlen]!='\\')) return fail(EACCES);
    for(size_t j=0;j<fs->rootlen;j++) if(path[j]!=fs->root[j]) return fail(EACCES);
    path[len]=0;
    UNICODE_STRING u;
    RtlInitUnicodeString(&u,path+fs->rootlen+(fs->rootlen>7 && len>fs->rootlen));
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    oa.RootDirectory=fs->rt_root;
    oa.ObjectName=&u;
    IO_STATUS_BLOCK io;
    HANDLE h;
    NTSTATUS s=NtOpenFile(&h,FILE_TRAVERSE,&oa,&io,7,FILE_DIRECTORY_FILE);
    if(s<0) return error(s);
    NtClose(h);
    return 0;
}

static int convert(const char *name,ULONG bytes,ULONG *count)
{
    FsWorkspace *fs=fs_workspace();
    WCHAR *input=fs->input;
    for(unsigned i=0;i<4;i++){
        Conversion *c=&fs->conversions[i];
        if(c->bytes!=bytes) continue;
        ULONG j=0;
        while(j<bytes && c->key[j]==name[j]) j++;
        if(j!=bytes) continue;
        copy_units(input,c->units,c->count);
        *count=c->count;
        return 0;
    }
    ULONG size;
    if(RtlUTF8ToUnicodeN(input,sizeof fs->input,&size,name,bytes)!=0) return fail(EILSEQ);
    Conversion *c=&fs->conversions[fs->replacement++%4];
    volatile char *key=c->key;
    for(ULONG j=0;j<bytes;j++) key[j]=name[j];
    c->bytes=bytes;
    c->count=size/2;
    copy_units(c->units,input,c->count);
    *count=c->count;
    return 0;
}

static int resolve(const char *name,UNICODE_STRING *out)
{
    FsWorkspace *fs=fs_workspace();
    WCHAR *path=fs->path;
    WCHAR *input=fs->input;
    if(!name) return fail(EFAULT);
    if(!*name) return fail(ENOENT);
    ULONG bytes=0,n;
    while(name[bytes]) if(++bytes>=CAP) return fail(ENAMETOOLONG);
    if(convert(name,bytes,&n)) return -1;
    input[n]=0;
    for(ULONG i=0;i<n;i++) if(input[i]=='/') input[i]='\\';
    if(init_dir()) return -1;
    path[0]='\\';path[1]='?';path[2]='?';path[3]='\\';
    size_t len=4,i=0;
    int slot=fs->cwd_anchor,match=0;
    if(input[0]=='\\'){
        if(n>=2 && input[1]=='\\') return fail(EACCES);
        if(n>=2 && drive_letter(input[1]) && (n==2 || input[2]=='\\')){
            input[0]=drive_letter(input[1]);
            input[1]=':';
            if(n==2){input[2]='\\';input[3]=0;n=3;}
        }else{
            slot=1+ns_find(&rt_mounts,input,0,&match);
            if(!slot) return fail(EACCES);
        }
    }
    if(!match && n>=3 && input[1]==':' && input[2]=='\\'){
        input[0]=drive_letter(input[0]);
        slot=physical_anchor(input);
    }
    if(select_anchor(slot)) return -1;
    if(match){
        copy_units(path,fs->root,fs->rootlen);
        len=fs->rootlen;
        i=(size_t)match;
    }else if(n>=3 && input[1]==':' && input[2]=='\\'){
        WCHAR drive=drive_letter(input[0]);
        if(!drive) return fail(EINVAL);
        path[len++]=drive;path[len++]=':';path[len++]='\\';
        i=3;
    }else{
        if(input[0]=='\\') return fail(EACCES);
        size_t count=fs->cwd_len;
        if(count>CAP-5) return fail(ENAMETOOLONG);
        copy_units(path+len,fs->cwd,count);
        len+=count;
    }
    while(i<n){
        if(input[i]=='\\'){i++;continue;}
        size_t start=i;
        while(i<n && input[i]!='\\'){
            if(input[i]<32 || input[i]==':' || input[i]=='?' || input[i]=='*' ||
               input[i]=='"' || input[i]=='<' || input[i]=='>' || input[i]=='|') return fail(EINVAL);
            i++;
        }
        if(i-start==1 && input[start]=='.') continue;
        if(i-start==2 && input[start]=='.' && input[start+1]=='.'){
            if(len<=fs->rootlen) return fail(EACCES);
            if(check_parent(len)) return -1;
            while(len>7 && path[len-1]!='\\') --len;
            if(len>7) --len;
            continue;
        }
        if(i-start>255) return fail(ENAMETOOLONG);
        if(reserved(input+start,i-start)) return fail(EINVAL);
        if(input[i-1]==' ' || input[i-1]=='.') return fail(EINVAL);
        if(len+1+i-start>=CAP) return fail(ENAMETOOLONG);
        if(len>7) path[len++]='\\';
        copy_units(path+len,input+start,i-start);
        len+=i-start;
    }
    path[len]=0;
    if(len<fs->rootlen || (fs->rootlen>7 && len>fs->rootlen && path[fs->rootlen]!='\\')) return fail(EACCES);
    for(size_t j=0;j<fs->rootlen;j++) if(path[j]!=fs->root[j]) return fail(EACCES);
    RtlInitUnicodeString(out,path+fs->rootlen+(fs->rootlen>7 && len>fs->rootlen));
    return 0;
}

static int error(NTSTATUS s)
{
    switch((ULONG)s){
    case 0xc0000034: case 0xc000003a: return fail(ENOENT);
    case 0xc0000035: return fail(EEXIST);
    case 0xc00000d4: return fail(EXDEV); /* STATUS_NOT_SAME_DEVICE */
    case 0xc0000103: return fail(ENOTDIR);
    case 0xc00000ba: return fail(EISDIR);
    /* OBJ_DONT_REPARSE can report a policy denial for an untrusted junction. */
    case 0xc00004bc: /* STATUS_UNTRUSTED_MOUNT_POINT */
    case 0xc000050b: /* STATUS_REPARSE_POINT_ENCOUNTERED */
    case 0xc0000022: return fail(EACCES);
    case 0xc0000043: return fail(EBUSY);
    case 0xc0000101: return fail(ENOTEMPTY);
    case 0xc000007f: return fail(ENOSPC);
    default:return fail(EIO);
    }
}

API NtReadFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtWriteFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);

static const char magic[]="!<symlink>";

#ifndef NIXSPAN_HOSTED_FILES
/* Only inspect the final object of no-follow metadata requests. No handle
   opened this way is used as a directory, for data I/O or for mutation. */
static int reparse_text(HANDLE h)
{
    FsWorkspace *fs=fs_workspace();
    char *target_text=fs->target_text;
    struct {
        ULONG tag;
        USHORT length,reserved,offset,size,print,print_size;
        WCHAR body[(MAXIMUM_REPARSE_DATA_BUFFER_SIZE-16)/2];
    } data;
    IO_STATUS_BLOCK io={0};
    NTSTATUS s=NtFsControlFile(h,NULL,NULL,NULL,&io,FSCTL_GET_REPARSE_POINT,
                               NULL,0,&data,sizeof data);
    if(s<0) return error(s);
    if(s || io.Information<16 || io.Information>sizeof data ||
       (size_t)data.length+8!=io.Information) return fail(EIO);
    /* Both recognized tags hold byte offsets into a UTF-16 path buffer.
       Use the substitute name. The optional display name is not authoritative. */
    ULONG skip=0;
    int relative=0;
    if(data.tag==IO_REPARSE_TAG_SYMLINK){
        if(data.length<12 || data.body[1] || data.body[0]>1) return fail(EINVAL);
        relative=data.body[0];
        skip=4;
    }else if(data.tag!=IO_REPARSE_TAG_MOUNT_POINT) return fail(ENOTSUP);
    ULONG available=data.length-8u-skip;
    if(!data.size || ((data.size|data.offset)&1) ||
       (ULONG)data.offset+data.size>available) return fail(EINVAL);
    const WCHAR *name=data.body+(skip+data.offset)/2;
    ULONG len=data.size/2;
    for(ULONG i=0;i<len;i++) if(!name[i]) return fail(EINVAL);
    if(relative){
        if(name[0]=='\\' || name[0]=='/' || (len>=2 && name[1]==':')) return fail(EINVAL);
    }else{
        if(len<7 || name[0]!='\\' || name[1]!='?' || name[2]!='?' || name[3]!='\\' ||
           !drive_letter(name[4]) || name[5]!=':' || name[6]!='\\') return fail(ENOTSUP);
        name+=4;
        len-=4;
    }
    ULONG bytes;
    s=RtlUnicodeToUTF8N(target_text,CAP-1,&bytes,name,len*2);
    if(s) return fail(s==(NTSTATUS)0xc0000023?ENAMETOOLONG:EILSEQ);
    if(!relative){
        target_text[1]=(char)(target_text[0]|32);
        target_text[0]='/';
    }
    for(ULONG i=0;i<bytes;i++) if(target_text[i]=='\\') target_text[i]='/';
    target_text[bytes]=0;
    return (int)bytes;
}

#endif

static int system_file(HANDLE h)
{
    struct { LONGLONG time[4]; ULONG attrs; } basic;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtQueryInformationFile(h,&io,&basic,sizeof basic,(FILE_INFORMATION_CLASS)4);
    if(s<0) return error(s);
    return (basic.attrs&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_DIRECTORY))==FILE_ATTRIBUTE_SYSTEM;
}

/* A SYSTEM file contains only a versioned identity and Unix mode.
   Reopen by handle so a rename cannot substitute a different marker. */
typedef struct { BYTE magic[12],key[16]; ULONG mode; } FifoTag;
static const BYTE fifo_magic[12]="!<nxfifo:1>";
static int fifo_tag(HANDLE file,FifoTag *tag)
{
    UNICODE_STRING empty={0};
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.RootDirectory=file,.ObjectName=&empty};
    HANDLE h;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtOpenFile(&h,FILE_READ_DATA|SYNCHRONIZE,&oa,&io,7,
                          FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
    if(s<0) return error(s);
    BYTE data[sizeof *tag+1];
    s=NtReadFile(h,NULL,NULL,NULL,&io,data,sizeof data,NULL,NULL);
    NtClose(h);
    if((ULONG)s==0xc0000011) return 0;
    if(s<0) return error(s);
    if(io.Information<sizeof fifo_magic || memcmp(data,fifo_magic,sizeof fifo_magic)) return 0;
    if(io.Information!=sizeof *tag) return fail(EIO);
    memcpy(tag,data,sizeof *tag);
    return tag->mode&~0777u?fail(EIO):1;
}

static int file_id(HANDLE h,ino_t *out)
{
    LARGE_INTEGER id={0};
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtQueryInformationFile(h,&io,&id,sizeof id,(FILE_INFORMATION_CLASS)6);
    if(s<0) return error(s);
    if(io.Information!=sizeof id) return fail(EIO);
    *out=(ino_t)id.QuadPart;
    return 0;
}

/* Positive byte length for a link, zero for unrelated system files.
   A complete magic prefix requires a well-formed link payload. */
static int decode_link_at(HANDLE parent,UNICODE_STRING *u,const ino_t *expected)
{
    FsWorkspace *fs=fs_workspace();
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    oa.RootDirectory=parent;
    oa.ObjectName=u;
    IO_STATUS_BLOCK io;
    HANDLE h;
    NTSTATUS s=NtOpenFile(&h,FILE_READ_DATA|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&oa,&io,
        FILE_SHARE_READ,FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
    if(s<0) return error(s);
    if(expected){
        /* lstat keeps its metadata handle open. Do not combine metadata from
           one object with the link payload from a replacement at the same name. */
        ino_t id;
        int rc=file_id(h,&id);
        if(rc || id!=*expected){
            NtClose(h);
            return rc?-1:fail(EAGAIN);
        }
    }
    int marked=system_file(h);
    if(marked!=1){NtClose(h);return marked<0?-1:fail(EINVAL);}
    s=NtReadFile(h,NULL,NULL,NULL,&io,&fs->link_data,sizeof fs->link_data,NULL,NULL);
    NtClose(h);
    if((ULONG)s==0xc0000011) return 0;
    if(s<0) return error(s);
    if(io.Information<10) return 0;
    for(int j=0;j<10;j++) if(fs->link_data.cookie[j]!=magic[j]) return 0;
    if(io.Information<16 || io.Information>=sizeof fs->link_data ||
       io.Information%2 || fs->link_data.bom!=0xfeff) return fail(EINVAL);
    ULONG n=((ULONG)io.Information-14)/2;
    if(fs->link_data.target[n]) return fail(EINVAL);
    for(ULONG i=0;i<n;i++) if(!fs->link_data.target[i]) return fail(EINVAL);
    ULONG bytes;
    if(RtlUnicodeToUTF8N(fs->target_text,CAP-1,&bytes,fs->link_data.target,n*2)!=0) return fail(EILSEQ);
    fs->target_text[bytes]=0;
    return (int)bytes;
}

static int decode_link(UNICODE_STRING *u){return decode_link_at(fs_workspace()->rt_root,u,NULL);}

static int expand_link(UNICODE_STRING *u,size_t end)
{
    FsWorkspace *fs=fs_workspace();
    char *target_text=fs->target_text;
    char *expanded=fs->expanded;
    size_t start=end;
    while(start && u->Buffer[start-1]!='\\') --start;
    ULONG offset=0;
    if(target_text[0]!='/' && target_text[0]!='\\' && target_text[1]!=':'){
        size_t prefix=(size_t)(u->Buffer+start-(fs->path+4));
        if(RtlUnicodeToUTF8N(expanded,CAP-1,&offset,fs->path+4,(ULONG)prefix*2)!=0)
            return fail(ENAMETOOLONG);
    }
    for(size_t i=0;target_text[i];i++){
        if(offset>=CAP-1) return fail(ENAMETOOLONG);
        expanded[offset++]=target_text[i];
    }
    ULONG tail;
    if(RtlUnicodeToUTF8N(expanded+offset,CAP-1-offset,&tail,u->Buffer+end,
        (ULONG)(u->Length-end*2))!=0) return fail(ENAMETOOLONG);
    expanded[offset+tail]=0;
    int anchor=fs->active;
    if(resolve(expanded,u)) return -1;
    return fs->active==anchor?0:fail(EACCES);
}

static int follow_prefix(UNICODE_STRING *u)
{
    FsWorkspace *fs=fs_workspace();
    for(size_t j=u->Length/2;j;){
        if(u->Buffer[--j]!='\\') continue;
        UNICODE_STRING part=*u;
        part.Length=(USHORT)(j*2);
        part.MaximumLength=part.Length;
        OBJECT_ATTRIBUTES oa={0};
        oa.Length=sizeof oa;
        oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
        oa.RootDirectory=fs->rt_root;
        oa.ObjectName=&part;
        IO_STATUS_BLOCK io;
        HANDLE h;
        NTSTATUS s=NtOpenFile(&h,FILE_READ_ATTRIBUTES,&oa,&io,7,0);
        if((ULONG)s==0xc000003a || (ULONG)s==0xc0000103) continue;
        if(s<0) return error(s);
        int marked=system_file(h);
        NtClose(h);
        if(marked<=0) return marked;
        int bytes=decode_link(&part);
        if(!bytes) return fail(ENOTDIR);
        if(bytes<0 || expand_link(u,j)) return -1;
        return 1;
    }
    return 0;
}

typedef struct {
    LONGLONG id,created,accessed,written,changed,allocated,size;
    ULONG attrs,tag,links,access;
} FileStat;

typedef struct {
    UNICODE_STRING name;
    FileStat data;
    int anchor,probe;
} Lookup;


/* Only cached local volume IDs allow metadata() to run without a handle.
   Keep the original open for links, short aliases and script detection. */
static int by_name(OBJECT_ATTRIBUTES *oa,Lookup *lookup,ULONG probe)
{
    FsWorkspace *fs=fs_workspace();
    UNICODE_STRING *u=oa->ObjectName;
    if(fs->active<0 || fs->volumes[fs->active].state<=0 || !u->Length) return 0;
    for(ULONG i=u->Length/2;i && u->Buffer[i-1]!='\\';i--)
        if(u->Buffer[i-1]=='~') return 0;
    /* Avoid an extra query per entry during runs of shebang probes. */
    if(probe && fs->skip){fs->skip--;return 0;}
    IO_STATUS_BLOCK io;
    FileStat *d=&lookup->data;
    NTSTATUS s=NtQueryInformationByName(oa,&io,d,sizeof *d,(FILE_INFORMATION_CLASS)68);
    if((ULONG)s==0xc0000034) return error(s);
    if(s || (d->attrs&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_SYSTEM))) return 0;
    ULONG required=FILE_READ_ATTRIBUTES|SYNCHRONIZE;
    if((d->access&required)!=required) return 0;
    if(probe && !(d->attrs&FILE_ATTRIBUTE_DIRECTORY) && d->size>=3){
        fs->skip=4;
        return 0;
    }
    lookup->name=*u;
    lookup->anchor=fs->active;
    lookup->probe=0;
    return 1;
}

static int query_stat(HANDLE h,FileStat *data)
{
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtQueryInformationFile(h,&io,data,sizeof *data,(FILE_INFORMATION_CLASS)68);
    return s<0?error(s):0;
}

/* A metadata lookup can follow a directory link in the prefix while
   retaining the final component. Mutation paths keep their own policies. */
#ifdef NX_LIFE_TRACE
#include "lifecycle/child.h"
static int timed_acquire(const char *,HANDLE *,ULONG,ULONG,ULONG,int,Lookup *,FifoTag *);
static int acquire_path(const char *name,HANDLE *h,ULONG rights,ULONG how,ULONG options,
                        int follow,Lookup *lookup,FifoTag *fifo)
{
    long long start=life_counter();
    int rc=timed_acquire(name,h,rights,how,options,follow,lookup,fifo);
    life_ticks[6]+=life_counter()-start;
    life_ticks[7]++;
    return rc;
}
#define ACQUIRE_IMPL timed_acquire
#else
#define ACQUIRE_IMPL acquire_path
#endif
static int ACQUIRE_IMPL(const char *name,HANDLE *h,ULONG rights,ULONG how,ULONG options,
                        int follow,Lookup *lookup,FifoTag *fifo)
{
    FsWorkspace *fs=fs_workspace();
    UNICODE_STRING u;
    if(resolve(name,&u)) return -1;
    size_t n=0;
    while(name[n]) ++n;
    if(name[n-1]=='/' || name[n-1]=='\\' ||
       (n>=2 && name[n-1]=='.' && (name[n-2]=='/' || name[n-2]=='\\'))){
        if(options&FILE_NON_DIRECTORY_FILE) return fail(ENOTDIR);
        options|=FILE_DIRECTORY_FILE;
    }
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    oa.ObjectName=&u;
    oa.RootDirectory=fs->rt_root;
    if(lookup && !follow && !(options&FILE_DIRECTORY_FILE)) options|=FILE_OPEN_REPARSE_POINT;
    IO_STATUS_BLOCK io;
    for(int depth=0;depth<=32;depth++){
        /* A mounted stat may need the shebang. Try the same read and execute
           rights as rt_script_kind, falling back to metadata-only access. */
        ULONG probe=0;
#ifndef NIXSPAN_HOSTED_FILES
        if(lookup && rt_mounts.count && u.Length && !(options&FILE_DIRECTORY_FILE) &&
           !ns_exe_suffix(u.Buffer,u.Length/2)) probe=FILE_READ_DATA|FILE_EXECUTE;
#endif
        if(lookup && !(options&FILE_DIRECTORY_FILE)){
            int fast=by_name(&oa,lookup,probe);
            if(fast<0) return -1;
            if(fast){*h=NULL;return 0;}
        }
        NTSTATUS s=NtCreateFile(h,rights|probe|SYNCHRONIZE|FILE_READ_ATTRIBUTES,&oa,&io,NULL,
            creation_attributes(how,options),FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,how,
            options|FILE_SYNCHRONOUS_IO_NONALERT,NULL,0);
        if(probe && s<0 && (ULONG)s!=0xc0000034 && (ULONG)s!=0xc000003a){
            probe=0;
            s=NtCreateFile(h,rights|SYNCHRONIZE|FILE_READ_ATTRIBUTES,&oa,&io,NULL,
                creation_attributes(how,options),FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,how,
                options|FILE_SYNCHRONOUS_IO_NONALERT,NULL,0);
        }
        if(s<0){
            if(!follow && !lookup) return error(s);
            if(how==FILE_OPEN && (ULONG)s==0xc0000034) return error(s);
            if(!follow && (ULONG)s!=0xc000003a && (ULONG)s!=0xc0000103) return error(s);
            int retry=follow_prefix(&u);
            if(retry<0) return -1;
            if(retry) continue;
            if((options&FILE_DIRECTORY_FILE) && s==(NTSTATUS)0xc0000103 &&
               decode_link(&u)>0){
                if(expand_link(&u,u.Length/2)) return -1;
                continue;
            }
            return error(s);
        }
        if(lookup){
            lookup->name=u;
            lookup->anchor=fs->active;
            lookup->probe=probe!=0;
            if(query_stat(*h,&lookup->data)){NtClose(*h);return -1;}
        }
        if(!follow || how==FILE_CREATE) return 0;
        int marked=lookup?
            (lookup->data.attrs&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_DIRECTORY))==FILE_ATTRIBUTE_SYSTEM:
            system_file(*h);
        if(!marked) return 0;
        if(marked<0){NtClose(*h);return -1;}
        if(fifo || (lookup && lookup->data.size==sizeof(FifoTag))){
            FifoTag tag;
            int found=fifo_tag(*h,&tag);
            if(found<0){NtClose(*h);return -1;}
            if(found){
                if(fifo) *fifo=tag;
                return 0;
            }
        }
        /* A SYSTEM attribute alone does not establish that a file is a link.
           Keep the original handle for ordinary read-only system files. */
        int readonly=how==FILE_OPEN && !(rights&~(FILE_READ_DATA|FILE_READ_ATTRIBUTES));
        int bytes;
        if(readonly){
            ino_t id;
            if(lookup) id=(ino_t)lookup->data.id;
            else if(file_id(*h,&id)){NtClose(*h);return -1;}
            bytes=decode_link_at(fs->rt_root,&u,&id);
            if(!bytes) return 0;
            NtClose(*h);
        }else{
            NtClose(*h);
            bytes=decode_link(&u);
        }
        if(!bytes) return fail(EACCES);
        if(bytes<0 || expand_link(&u,u.Length/2)) return -1;
    }
    return fail(ELOOP);
}

static int acquire_mode(const char *name,HANDLE *h,ULONG rights,ULONG how,ULONG options,int follow)
{
    return acquire_path(name,h,rights,how,options,follow,NULL,NULL);
}

static int acquire(const char *name,HANDLE *h,ULONG rights,ULONG how,ULONG options)
{
    return acquire_mode(name,h,rights,how,options,!(rights&DELETE) && how!=FILE_CREATE);
}

static int info(HANDLE h,FILE_STANDARD_INFORMATION *data)
{
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtQueryInformationFile(h,&io,data,sizeof *data,FileStandardInformation);
    return s<0?error(s):0;
}

API NtQueryVolumeInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,ULONG);

static int validate_open(int flags)
{
    int acc=flags&O_ACCMODE;
    /* Regular disk files always have synchronous I/O. O_NONBLOCK is a
       status flag here and does not change the requested NT access mask. */
    if(acc==O_ACCMODE || flags&~(O_ACCMODE|O_CREAT|O_EXCL|O_TRUNC|O_APPEND|O_CLOEXEC|O_NONBLOCK) ||
       ((flags&O_TRUNC) && (!acc || (flags&O_APPEND)))) return fail(EINVAL);
    return 0;
}

/* Both descriptor tables use the same path, link and truncation checks.
   A successful call transfers a non-inheritable synchronous file handle. */
static int open_file(const char *name,int flags,HANDLE *handle,FifoTag *fifo)
{
    if(validate_open(flags)) return -1;
    int acc=flags&O_ACCMODE;
    ULONG rights=FILE_READ_ATTRIBUTES|(acc==O_WRONLY?0:FILE_READ_DATA);
    if(acc) rights|=(flags&O_APPEND)?FILE_APPEND_DATA:FILE_WRITE_DATA;
    if(acc && (flags&O_CREAT)) rights|=FILE_WRITE_ATTRIBUTES;
    ULONG how=flags&O_CREAT?(flags&O_EXCL?FILE_CREATE:FILE_OPEN_IF):FILE_OPEN;
    HANDLE h;
    if(acquire_path(name,&h,rights,how,FILE_NON_DIRECTORY_FILE,how!=FILE_CREATE,NULL,fifo)) return -1;
    if(fifo && fifo->magic[0]){*handle=h;return 0;}
    if(acc){
        FILE_STANDARD_INFORMATION data;
        if(info(h,&data)){
            NtClose(h);
            return -1;
        }
        if(data.links!=1){
            NtClose(h);
            return fail(EACCES);
        }
        if(flags&O_TRUNC){
            IO_STATUS_BLOCK io;
            LARGE_INTEGER zero={0};
            NTSTATUS s=NtSetInformationFile(h,&io,&zero,sizeof zero,(FILE_INFORMATION_CLASS)20);
            if(s<0){
                NtClose(h);
                return error(s);
            }
        }
    }
    *handle=h;
    return 0;
}

int rt_open_regular(const char *name,int flags,HANDLE *handle)
{
    FifoTag tag={0};
    if(open_file(name,flags,handle,&tag)) return -1;
    if(!tag.magic[0]) return 0;
    /* A hosted regular-file handle cannot represent a Native FIFO. */
    NtClose(*handle);
    return fail(ENOTSUP);
}

static struct timespec stamp(LONGLONG t)
{
    struct timespec value;
    value.tv_sec=t/10000000-11644473600LL;
    value.tv_nsec=(long)(t%10000000)*100;
    return value;
}

/* Keep root handles open for the process lifetime. Only local relative paths that prohibit reparsing
   can share the volume serial. Query the actual file for all other sources, including arbitrary descriptors. */
static int volume_id(HANDLE h,int anchor,dev_t *out)
{
    FsWorkspace *fs=fs_workspace();
    IO_STATUS_BLOCK io;
    if(anchor>=0){
        if(!fs->volumes[anchor].state){
            struct { ULONG type,flags; } device;
            NTSTATUS s=NtQueryVolumeInformationFile(rt_anchors[anchor],&io,&device,sizeof device,4);
            if(s || device.type!=FILE_DEVICE_DISK || (device.flags&0x10 /* FILE_REMOTE_DEVICE */))
                fs->volumes[anchor].state=-1;
        }
        if(fs->volumes[anchor].state>0){
            *out=fs->volumes[anchor].serial;
            return 0;
        }
    }
    struct { LONGLONG created; ULONG serial,length; WCHAR label[256]; } volume;
    NTSTATUS s=NtQueryVolumeInformationFile(h,&io,&volume,sizeof volume,1);
    if(s<0) return error(s);
    *out=volume.serial;
    if(anchor>=0 && !fs->volumes[anchor].state){
        fs->volumes[anchor].serial=*out;
        fs->volumes[anchor].state=1;
    }
    return 0;
}

#ifdef NX_LIFE_TRACE
static int timed_metadata(HANDLE,struct stat *,const Lookup *);
static int metadata(HANDLE h,struct stat *st,const Lookup *lookup)
{
    long long start=life_counter();
    int rc=timed_metadata(h,st,lookup);
    life_ticks[8]+=life_counter()-start;
    life_ticks[9]++;
    return rc;
}
#define METADATA_IMPL timed_metadata
#else
#define METADATA_IMPL metadata
#endif
static int METADATA_IMPL(HANDLE h,struct stat *st,const Lookup *lookup)
{
    FileStat d;
    if(lookup) d=lookup->data;
    else if(query_stat(h,&d)) return -1;
    int anchor=lookup && !(d.attrs&FILE_ATTRIBUTE_REPARSE_POINT)?lookup->anchor:-1;
    if(volume_id(h,anchor,&st->st_dev)) return -1;
    st->st_uid=getuid();
    st->st_gid=getgid();
    st->st_rdev=0;
    st->st_ino=(unsigned long long)d.id;
    st->st_mode=(d.attrs&FILE_ATTRIBUTE_DIRECTORY?S_IFDIR:S_IFREG)|
                ns_file_mode(h,d.attrs,lookup?&lookup->name:NULL);
    st->st_nlink=d.links;
    st->st_size=d.size;
    st->st_blocks=d.allocated/512;
    st->st_blksize=4096;
    st->st_birthtim=stamp(d.created);
    st->st_atim=stamp(d.accessed);
    st->st_mtim=stamp(d.written);
    st->st_ctim=stamp(d.changed);
    if(h && (d.attrs&FILE_ATTRIBUTE_SYSTEM) && S_ISREG(st->st_mode) && d.size==sizeof(FifoTag)){
        FifoTag tag;
        int found=fifo_tag(h,&tag);
        if(found<0) return -1;
        if(found){
            st->st_mode=S_IFIFO|tag.mode;
            st->st_size=st->st_blocks=0;
        }
    }
    return 0;
}

#ifndef NIXSPAN_HOSTED_FILES
/* Virtual character devices. Match only this complete Unix name.
   It never resolves a Windows device name or opens a file outside rt_root. */
static int null_name(const char *name)
{
    static const char target[]="/dev/null";
    if(!name) return 0;
    for(size_t i=0;i<sizeof target;i++) if(name[i]!=target[i]) return 0;
    return 1;
}

static int random_name(const char *name)
{
    return name && !strcmp(name,"/dev/urandom");
}

static int tty_name(const char *name)
{
    return name && (!strcmp(name,"/dev/tty") ||
                    (!strncmp(name,"/dev/pts/",9) && rt_own_terminal(name)));
}

static int tty_stat(struct stat *st)
{
    *st=(struct stat){.st_mode=S_IFCHR|0600,.st_nlink=1,.st_ino=3,.st_rdev=3,
                      .st_uid=getuid(),.st_gid=getgid(),.st_blksize=4096};
    return 0;
}

static int random_stat(struct stat *st)
{
    *st=(struct stat){.st_mode=S_IFCHR|0444,.st_nlink=1,.st_ino=2,.st_rdev=2,
                      .st_uid=getuid(),.st_gid=getgid(),.st_blksize=4096};
    return 0;
}

static int null_stat(struct stat *st)
{
    *st=(struct stat){.st_mode=S_IFCHR|0666,.st_nlink=1,.st_ino=1,.st_rdev=1,
                      .st_uid=getuid(),.st_gid=getgid(),.st_blksize=4096};
    return 0;
}

static const char *bin_alias(const char *name)
{
    if(rt_mounts.count && name && name[0]=='/' && name[1]=='u' && name[2]=='s' &&
       name[3]=='r' && name[4]=='/') return name+4;
    return name;
}

static int installed(const char *name)
{
    name=bin_alias(name);
    /* A package manager must see actual /bin files, including an unmatched
       module or a conflicting non-image file. Shell lookup hides both. */
    return !prefix_only && rt_shell_image && name && name[0]=='/' && name[1]=='b' && name[2]=='i' &&
           name[3]=='n' && (!name[4] || name[4]=='/');
}
static int bin_directory(const char *name)
{
    return installed(name) && (!bin_alias(name)[4] || !bin_alias(name)[5]);
}
static int open_bin(HANDLE *,ULONG);
static int command_info(const char *,struct stat *,int);
#endif

#ifndef NIXSPAN_HOSTED_FILES
#include "core/shebang.h"

static int script_header(HANDLE h)
{
    char head[256];
    IO_STATUS_BLOCK io;
    return NtReadFile(h,NULL,NULL,NULL,&io,head,sizeof head,NULL,NULL)==0
        ?ns_shebang(head,io.Information):0;
}

int rt_script_kind(const char *name)
{
    if(!rt_mounts.count || installed(name) || null_name(name)) return 0;
    HANDLE h;
    if(acquire(name,&h,FILE_READ_ATTRIBUTES|FILE_READ_DATA|FILE_EXECUTE,FILE_OPEN,FILE_NON_DIRECTORY_FILE))
        return 0;
    int kind=script_header(h);
    NtClose(h);
    return kind;
}

static void script_mode(const char *name,struct stat *st,HANDLE h,const Lookup *lookup)
{
    if(!S_ISREG(st->st_mode) || (st->st_mode&0100) || st->st_size<3) return;
    int saved=errno;
    int direct=lookup->probe && !(lookup->data.attrs&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_REPARSE_POINT));
    if(direct?script_header(h):rt_script_kind(name)) st->st_mode|=0100;
    errno=saved;
}
#endif

static int root_parent(const char *name)
{
    return name && name[0]=='/' && name[1]=='.' && name[2]=='.' &&
           (!name[3] || (name[3]=='/' && !name[4]));
}

int stat(const char *name,struct stat *st)
{
    /* A virtual mount's root is its own parent for metadata queries.
       No traversal, open or mutation through ".." is authorized here. */
    if(root_parent(name)) name="/";
    if(name && name[0]=='.' && name[1]=='.' && !name[2] &&
       nixspan_cwd_is_root()==1 && fs_workspace()->cwd_anchor) name=".";
    if(st && name && !rt_mounts.count && name[0]=='/' && !name[1]){
        if(init_dir()) return -1;
        return metadata(rt_anchors[0],st,NULL);
    }
    HANDLE h;
    if(!st) return fail(EFAULT);
#ifndef NIXSPAN_HOSTED_FILES
    if(random_name(name)) return random_stat(st);
    if(null_name(name)) return null_stat(st);
    if(tty_name(name)) return tty_stat(st);
    if(installed(name)) return command_info(name,st,0);
#endif
    Lookup lookup;
    if(acquire_path(name,&h,FILE_READ_ATTRIBUTES,FILE_OPEN,0,1,&lookup,NULL)){
#ifndef NIXSPAN_HOSTED_FILES
        int saved=errno;
        if((saved==ENOENT || saved==EACCES) && rt_console_image(name,NULL,st)) return 0;
        errno=saved;
#endif
        return -1;
    }
    int rc=metadata(h,st,&lookup);
#ifndef NIXSPAN_HOSTED_FILES
    if(!rc) script_mode(name,st,h,&lookup);
#endif
    if(h) NtClose(h);
    return rc;
}

/* The hosted CRT supplies its own descriptor table and stream lifetimes. */
#ifndef NIXSPAN_HOSTED_FILES
/* Probe actual NT rights without opening for creation or truncation.
   FILE_EXECUTE, FILE_READ_DATA and FILE_WRITE_DATA share their bits with
   directory traverse, list and add-file. Never infer rights from display IDs. */
static ULONG access_rights(int mode)
{
    ULONG rights=FILE_READ_ATTRIBUTES;
    if(mode&R_OK) rights|=FILE_READ_DATA;
    if(mode&W_OK) rights|=FILE_WRITE_DATA;
    if(mode&X_OK) rights|=FILE_EXECUTE;
    return rights;
}

static int check_access(const char *name,int mode,int follow)
{
    if(mode&~(X_OK|W_OK|R_OK)) return fail(EINVAL);
    if(random_name(name)) return mode&(W_OK|X_OK)?fail(EACCES):0;
    if(null_name(name) || tty_name(name)) return mode&X_OK?fail(EACCES):0;
    if(bin_directory(name)){
        if(mode&W_OK) return fail(EACCES);
        HANDLE bin;
        ULONG access=FILE_READ_ATTRIBUTES;
        if(mode&R_OK) access|=FILE_LIST_DIRECTORY;
        if(mode&X_OK) access|=FILE_TRAVERSE;
        if(open_bin(&bin,access)) return -1;
        NtClose(bin);
        return 0;
    }
    if(installed(name)) return command_info(name,NULL,mode);
    HANDLE h;
    if(acquire_mode(name,&h,access_rights(mode),FILE_OPEN,0,follow)){
        int saved=errno;
        if(follow && mode==X_OK && (saved==ENOENT || saved==EACCES) && rt_console_image(name,NULL,NULL)) return 0;
        errno=saved;
        return -1;
    }
    int rc=0;
    if((mode&X_OK) && rt_mounts.count){
        FILE_STANDARD_INFORMATION data;
        if(info(h,&data)) rc=-1;
        else if(!data.Directory && !ns_handle_exe(h)){
            int link=follow?0:system_file(h);
            if(link<0) rc=-1;
            else if(link || !rt_script_kind(name)) rc=fail(EACCES);
        }
    }
    if(!rc && (mode&W_OK)){
        FILE_STANDARD_INFORMATION data;
        if(info(h,&data)) rc=-1;
        else if(!data.Directory && data.links!=1) rc=fail(EACCES);
    }
    NtClose(h);
    return rc;
}

int access(const char *name,int mode){return check_access(name,mode,1);}

/* Native processes have one Windows token for both checks. */
int eaccess(const char *name,int mode){return access(name,mode);}

/* Keep every component anchored to the descriptor. Reject traversal and reparse points. */
static int child_name(int fd,const char *name,HANDLE *parent,UNICODE_STRING *child)
{
    FsWorkspace *fs=fs_workspace();
    WCHAR *input=fs->input;
    if(!name) return fail(EFAULT);
    if(!*name) return fail(ENOENT);
    *parent=rt_file(fd);
    if(!*parent) return -1;
    FILE_STANDARD_INFORMATION data;
    if(info(*parent,&data)) return -1;
    if(!data.Directory) return fail(ENOTDIR);
    ULONG bytes=0,n;
    while(name[bytes]){
        unsigned char c=(unsigned char)name[bytes++];
        if(c<32 || c==':' || c=='*' || c=='?' ||
           c=='"' || c=='<' || c=='>' || c=='|') return fail(EINVAL);
        if(bytes>=CAP) return fail(ENAMETOOLONG);
    }
    if(convert(name,bytes,&n)) return -1;
    /* Compact interior separators and "." in place. Never turn an absolute
       path or a trailing separator into a relative leaf for mutation. */
    if(!n || input[0]=='/' || input[0]=='\\') return fail(EINVAL);
    ULONG out=0;
    for(ULONG start=0,i=0;i<=n;i++){
        if(i<n && input[i]!='/' && input[i]!='\\') continue;
        if(i<n && (i==start || (i==start+1 && input[start]=='.'))){
            start=i+1;
            continue;
        }
        if(i==start || input[i-1]=='.' || input[i-1]==' ' || reserved(input+start,i-start)) return fail(EINVAL);
        if(i-start>255) return fail(ENAMETOOLONG);
        if(out) input[out++]='\\';
        while(start<i) input[out++]=input[start++];
        start=i+1;
    }
    input[out]=0;
    RtlInitUnicodeString(child,input);
    return 0;
}

static int acquire_child(HANDLE parent,UNICODE_STRING *child,HANDLE *h,ULONG rights,ULONG options)
{
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.RootDirectory=parent;
    oa.ObjectName=child;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtOpenFile(h,rights|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&oa,&io,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,options|FILE_SYNCHRONOUS_IO_NONALERT);
    return s<0?error(s):0;
}

/* Reopen "." relative to the original handle. A duplicate would share its
   directory cursor. Leave create, remove and rename on child_name(). */
static int open_child(int fd,const char *name,HANDLE *h,ULONG rights,ULONG options)
{
    HANDLE parent;
    UNICODE_STRING child;
    if(name && name[0]=='.' && !name[1]){
        if(prefix_only) return fail(EACCES);
        parent=rt_file(fd);
        if(!parent) return -1;
        RtlInitUnicodeString(&child,L"");
        options|=FILE_DIRECTORY_FILE;
    }else if(child_name(fd,name,&parent,&child)) return -1;
    return acquire_child(parent,&child,h,rights,options);
}

int faccessat(int fd,const char *name,int mode,int flags)
{
    if((flags&~(AT_EACCESS|AT_SYMLINK_NOFOLLOW)) || (mode&~(R_OK|W_OK|X_OK))) return fail(EINVAL);
    if(!name) return fail(EFAULT);
    if(fd==AT_FDCWD || *name=='/') return check_access(name,mode,!(flags&AT_SYMLINK_NOFOLLOW));
    if(prefix_only) return fail(EACCES);
    /* Probe from the caller's directory, even after a rename. Never resolve
       a descriptor-relative script or simulated link through the cwd. */
    HANDLE h;
    if(open_child(fd,name,&h,access_rights(mode),0)) return -1;
    int rc=0;
    FILE_STANDARD_INFORMATION data;
    if(info(h,&data)) rc=-1;
    else if(!data.Directory){
        int marked=system_file(h);
        if(marked<0) rc=-1;
        else if(marked && !(flags&AT_SYMLINK_NOFOLLOW)) rc=fail(ELOOP);
        else if((mode&W_OK) && (data.links!=1 || marked)) rc=fail(EACCES);
        else if((mode&X_OK) && rt_mounts.count && !ns_handle_exe(h)) rc=fail(ENOTSUP);
    }
    NtClose(h);
    return rc;
}

static int create_child(int fd,const char *name,HANDLE *file,ULONG rights,ULONG how,ULONG options)
{
    UNICODE_STRING child;
    OBJECT_ATTRIBUTES oa={0};
    if(child_name(fd,name,&oa.RootDirectory,&child)) return -1;
    oa.Length=sizeof oa;
    oa.ObjectName=&child;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtCreateFile(file,rights|SYNCHRONIZE|FILE_READ_ATTRIBUTES,&oa,&io,NULL,
        creation_attributes(how,options),FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,how,
        options|FILE_SYNCHRONOUS_IO_NONALERT,NULL,0);
    return s<0?error(s):0;
}

int rt_fifo_info(HANDLE h,int flags,BYTE *key,struct stat *st)
{
    if(metadata(h,st,NULL)) return -1;
    int acc=flags&O_ACCMODE;
    if(!S_ISFIFO(st->st_mode) || st->st_nlink!=1 ||
       (acc!=O_WRONLY && !(st->st_mode&S_IRUSR)) ||
       (acc!=O_RDONLY && !(st->st_mode&S_IWUSR))) return fail(EACCES);
    if(key){
        FifoTag tag;
        if(fifo_tag(h,&tag)!=1) return fail(EIO);
        memcpy(key,tag.key,sizeof tag.key);
    }
    return 0;
}

static int fifo_open(HANDLE h,int flags,const FifoTag *tag)
{
    struct stat st;
    if(rt_fifo_info(h,flags,NULL,&st)){NtClose(h);return -1;}
    return rt_attach_fifo(h,flags,tag->key,&st);
}

static int open_marked(HANDLE h,int flags,int marked)
{
    FifoTag tag;
    int found=marked<0?-1:fifo_tag(h,&tag);
    if(found==1) return fifo_open(h,flags,&tag);
    NtClose(h);
    return found<0?-1:fail(ELOOP);
}

int ftruncate(int,off_t);
int openat(int fd,const char *name,int flags,...)
{
    /* An absolute POSIX path ignores dirfd. Use ordinary mount resolution
       so the current prefix and native access checks still apply. */
    if(name && name[0]=='/') fd=AT_FDCWD;
    if(fd==AT_FDCWD && (null_name(name) || tty_name(name) || random_name(name))){
        if(flags&O_DIRECTORY) return fail(ENOTDIR);
        return open(name,flags&~O_NOFOLLOW);
    }
    if(!(flags&O_DIRECTORY)){
        if(fd==AT_FDCWD && !(flags&O_NOFOLLOW)) return open(name,flags);
        if(flags&(O_ACCMODE|O_CREAT)){
            if(validate_open(flags&~O_NOFOLLOW)) return -1;
            if(!rt_available()) return fail(EMFILE);
            ULONG how=flags&O_CREAT?(flags&O_EXCL?FILE_CREATE:FILE_OPEN_IF):FILE_OPEN;
            ULONG rights=(flags&O_ACCMODE)==O_WRONLY?0:FILE_READ_DATA;
            if(flags&O_ACCMODE) rights|=(flags&O_APPEND)?FILE_APPEND_DATA:FILE_WRITE_DATA;
            if((flags&O_ACCMODE) && (flags&O_CREAT)) rights|=FILE_WRITE_ATTRIBUTES;
            HANDLE opened;
            /* Use one handle for the no-follow open, link checks and truncation.
               Never resolve an existing link between checking and writing. */
            if(fd==AT_FDCWD){
                if(acquire_mode(name,&opened,rights,how,FILE_NON_DIRECTORY_FILE,0)) return -1;
            }else if(create_child(fd,name,&opened,rights,how,FILE_NON_DIRECTORY_FILE)) return -1;
            int marked=system_file(opened);
            if(marked) return open_marked(opened,flags,marked);
            FILE_STANDARD_INFORMATION data;
            if(info(opened,&data) || data.links!=1){NtClose(opened);return fail(EACCES);}
            int out=rt_attach(opened,flags);
            if(out>=0 && (flags&O_TRUNC) && ftruncate(out,0)){
                int saved=errno;
                close(out);
                return fail(saved);
            }
            return out;
        }
        if(flags&~(O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK)) return fail(EINVAL);
        HANDLE file;
        if(fd==AT_FDCWD){
            if(acquire_mode(name,&file,FILE_READ_DATA,FILE_OPEN,0,0)) return -1;
        }else if(open_child(fd,name,&file,FILE_READ_DATA,0)) return -1;
        int marked=system_file(file);
        if(marked) return open_marked(file,flags,marked);
        return rt_attach(file,flags);
    }
    if((flags&~(O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK))!=O_DIRECTORY) return fail(EINVAL);
    HANDLE h;
    if(fd==AT_FDCWD){
        if(acquire_mode(name,&h,FILE_LIST_DIRECTORY|FILE_TRAVERSE,FILE_OPEN,FILE_DIRECTORY_FILE,0)) return -1;
    }else if(open_child(fd,name,&h,FILE_LIST_DIRECTORY|FILE_TRAVERSE,FILE_DIRECTORY_FILE)) return -1;
    return rt_attach(h,flags);
}

int open(const char *name,int flags,...)
{
    if(flags&(O_NOFOLLOW|O_DIRECTORY)) return openat(AT_FDCWD,name,flags);
    if(!rt_available()) return fail(EMFILE);
    if(tty_name(name)){
        if((flags&(O_CREAT|O_EXCL))==(O_CREAT|O_EXCL)) return fail(EEXIST);
        return rt_open_tty(flags&~(O_CREAT|O_TRUNC|O_APPEND));
    }
    if(random_name(name)){
        if(flags&~(O_CLOEXEC|O_NONBLOCK)) return fail(EACCES);
        return rt_attach_random();
    }
    if(null_name(name)){
        if(validate_open(flags)) return -1;
        if((flags&(O_CREAT|O_EXCL))==(O_CREAT|O_EXCL)) return fail(EEXIST);
        return rt_attach_null(flags);
    }
    HANDLE h;
    FifoTag tag={0};
    if(open_file(name,flags,&h,&tag)){
        /* Read-only directory descriptors work with or without O_DIRECTORY. */
        if(errno!=EISDIR || (flags&~(O_CLOEXEC|O_NONBLOCK))) return -1;
        return openat(AT_FDCWD,name,flags|O_DIRECTORY);
    }
    if(tag.magic[0]) return fifo_open(h,flags,&tag);
    return rt_attach(h,flags);
}

int creat(const char *name,unsigned mode)
{
    return open(name,O_WRONLY|O_CREAT|O_TRUNC,mode);
}

static int update_times(HANDLE h,const struct timespec times[2])
{
    FILE_STANDARD_INFORMATION data;
    if(info(h,&data)) return -1;
    if(!data.Directory && data.links!=1) return fail(EACCES);
    struct { LONGLONG created,accessed,written,changed; ULONG attributes; } basic={0};
    LARGE_INTEGER now={0};
    for(int i=0;i<2;i++){
        long ns=times?times[i].tv_nsec:UTIME_NOW;
        LONGLONG value;
        if(ns==UTIME_OMIT) continue;
        if(ns==UTIME_NOW){
            if(!now.QuadPart && NtQuerySystemTime(&now)<0) return fail(EIO);
            value=now.QuadPart;
        }else{
            if(ns<0 || ns>=1000000000) return fail(EINVAL);
            LONGLONG sec=times[i].tv_sec;
            if(sec < -11644473600LL || sec > (INT64_MAX-ns/100)/10000000-11644473600LL)
                return fail(EOVERFLOW);
            value=(sec+11644473600LL)*10000000+ns/100;
            if(!value) return fail(EOVERFLOW); /* NT reserves zero for unchanged. */
        }
        if(i) basic.written=value;
        else basic.accessed=value;
    }
    if(!basic.accessed && !basic.written) return 0;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtSetInformationFile(h,&io,&basic,sizeof basic,(FILE_INFORMATION_CLASS)4);
    return s<0?error(s):0;
}

int futimens(int fd,const struct timespec times[2])
{
    HANDLE h=rt_file(fd);
    return h?update_times(h,times):-1;
}

int utimensat(int fd,const char *name,const struct timespec times[2],int flags)
{
    if(flags&~AT_SYMLINK_NOFOLLOW) return fail(EINVAL);
    HANDLE h;
    if(fd==AT_FDCWD || (name && name[0]=='/')){
        if(acquire_mode(name,&h,FILE_WRITE_ATTRIBUTES,FILE_OPEN,0,!flags)) return -1;
    }else{
        if(prefix_only) return fail(EACCES);
        if(open_child(fd,name,&h,FILE_WRITE_ATTRIBUTES,0)) return -1;
        int marked=system_file(h);
        if(marked){NtClose(h);return marked<0?-1:fail(ELOOP);}
    }
    int rc=update_times(h,times);
    NtClose(h);
    return rc;
}

int fstat(int fd,struct stat *st)
{
    if(!st) return fail(EFAULT);
    int fifo=rt_fifo_stat(fd,st);
    if(fifo) return fifo<0?-1:0;
    if(rt_is_random(fd)) return random_stat(st);
    if(rt_is_null(fd)) return null_stat(st);
    HANDLE h=rt_file(fd);
    if(h) return metadata(h,st,NULL);
    if(errno!=ESPIPE) return -1;
    /* A broker stream has no file metadata, but is a valid descriptor. */
    if(isatty(fd)) return tty_stat(st);
    *st=(struct stat){.st_mode=S_IFIFO|0600,.st_nlink=1,.st_uid=getuid(),
                      .st_gid=getgid(),.st_blksize=4096};
    return 0;
}

/* On a link, report its target length and leave its bytes in target_text.
   Regular files return zero. All failures retain their original errno. */
static int link_metadata(int fd,const char *name,struct stat *st)
{
    FsWorkspace *fs=fs_workspace();
    HANDLE h,parent;
    Lookup lookup;
    if(fd==AT_FDCWD){
        if(acquire_path(name,&h,FILE_READ_ATTRIBUTES,FILE_OPEN,0,0,&lookup,NULL)) return -1;
        parent=fs->rt_root;
    }else{
        if(child_name(fd,name,&parent,&lookup.name) ||
           acquire_child(parent,&lookup.name,&h,0,FILE_OPEN_REPARSE_POINT)) return -1;
        lookup.anchor=-1;
        if(query_stat(h,&lookup.data)){NtClose(h);return -1;}
    }
    ULONG attrs=lookup.data.attrs;
    int rc=metadata(h,st,&lookup);
    if(!rc && (attrs&FILE_ATTRIBUTE_REPARSE_POINT))
        rc=reparse_text(h);
    else if(!rc && (attrs&FILE_ATTRIBUTE_SYSTEM) && S_ISREG(st->st_mode))
        rc=decode_link_at(parent,&lookup.name,&st->st_ino);
    if(rc>0){
        st->st_mode=S_IFLNK|(st->st_mode&0777);
        st->st_size=rc;
    }
    if(!rc && fd==AT_FDCWD) script_mode(name,st,h,&lookup);
    if(h) NtClose(h);
    return rc;
}

int fstatat(int fd,const char *name,struct stat *st,int flags)
{
    if(!st) return fail(EFAULT);
    if(fd!=AT_FDCWD && name && name[0]=='.' && !name[1]){
        if(flags&~AT_SYMLINK_NOFOLLOW) return fail(EINVAL);
        if(fstat(fd,st)) return -1;
        return S_ISDIR(st->st_mode)?0:fail(ENOTDIR);
    }
    if(name && name[0]=='/') fd=AT_FDCWD;
    if(flags==AT_SYMLINK_NOFOLLOW && root_parent(name)) return stat("/",st);
    if(fd==AT_FDCWD && (!flags || (flags==AT_SYMLINK_NOFOLLOW &&
       (installed(name) || null_name(name) || tty_name(name)))))
        return stat(name,st);
    if(!flags){
        int linked=link_metadata(fd,name,st);
        if(linked>0) return fail(ELOOP);
        return linked;
    }
    if(flags!=AT_SYMLINK_NOFOLLOW) return fail(EINVAL);
    /* Standalone tools have a confined root but no session mount table.
       Expose the anchor's metadata for GNU --preserve-root. */
    if(fd==AT_FDCWD && name && !rt_mounts.count && name[0]=='/' && !name[1])
        return stat(name,st);
    return link_metadata(fd,name,st)<0?-1:0;
}

int lstat(const char *name,struct stat *st){return fstatat(AT_FDCWD,name,st,AT_SYMLINK_NOFOLLOW);}

API LdrFindEntryForAddress(PVOID,PLDR_DATA_TABLE_ENTRY *);

/* The Native runtime is linked into the image that implements the tool.
   A pooled process runs a .nx.dll, whose public launcher is the .exe. */
static ssize_t read_image_link(char *buf,size_t cap)
{
    PLDR_DATA_TABLE_ENTRY entry;
    if(LdrFindEntryForAddress((PVOID)&read_image_link,&entry)<0) return fail(ENOENT);
    UNICODE_STRING image=entry->FullDllName;
    size_t n=image.Length/sizeof(WCHAR);
    if(!image.Buffer || n<3 || n>=CAP || !drive_letter(image.Buffer[0]) ||
       image.Buffer[1]!=':' || image.Buffer[2]!='\\') return fail(ENOENT);
    WCHAR full[CAP];
    copy_units(full,image.Buffer,n);
    if(n>7 && !memcmp(full+n-7,L".nx.dll",7*sizeof(WCHAR))){
        n-=7;
        copy_units(full+n,L".exe",4);
        n+=4;
    }
    full[n]=0;
    char *value=display_path(NULL,0,full,n,physical_anchor(full));
    if(!value) return -1;
    size_t bytes=min(cap,strlen(value));
    memcpy(buf,value,bytes);
    free(value);
    return (ssize_t)bytes;
}

ssize_t readlinkat(int fd,const char *name,char *buf,size_t cap)
{
    FsWorkspace *fs=fs_workspace();
    if(!buf || !cap || null_name(name)) return fail(EINVAL);
    if(name && !strcmp(name,"/proc/self/exe")) return read_image_link(buf,cap);
    struct stat st;
    int n=link_metadata(fd,name,&st);
    if(!n) return fail(EINVAL);
    if(n<0) return -1;
    size_t count=min(cap,(size_t)n);
    volatile char *dst=buf;
    for(size_t i=0;i<count;i++) dst[i]=fs->target_text[i];
    return (ssize_t)count;
}

ssize_t readlink(const char *name,char *buf,size_t cap){return readlinkat(AT_FDCWD,name,buf,cap);}

API NtQueryDirectoryFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,
                         FILE_INFORMATION_CLASS,BOOLEAN,PUNICODE_STRING,BOOLEAN);

/* FILE_ID_BOTH_DIR_INFORMATION, followed by length bytes of UTF-16. */
typedef struct {
    ULONG next,index;
    LONGLONG times[4],size,allocation;
    ULONG attrs,length,ea;
    BYTE shortlen,pad;
    WCHAR shortname[12];
    LONGLONG id;
} DirectoryRecord;
_Static_assert(sizeof(DirectoryRecord)==104,"directory record header");

struct rt_dir {
    HANDLE handle;
    int descriptor;
    BOOLEAN started,commands;
    struct dirent entry;
    ULONG offset,bytes;
    _Alignas(8) BYTE batch[4096];
};

DIR *opendir(const char *name)
{
    DIR *d=calloc(1,sizeof *d);
    if(!d) return NULL;
    d->descriptor=-1;
    /* A listing is never a general directory fd. No openat, mutation or
       child path resolution can use this private installation handle. */
    d->commands=(BOOLEAN)bin_directory(name);
    if(d->commands?open_bin(&d->handle,FILE_LIST_DIRECTORY|FILE_TRAVERSE):
       acquire(name,&d->handle,FILE_LIST_DIRECTORY,FILE_OPEN,FILE_DIRECTORY_FILE)){
        free(d);
        return NULL;
    }
    return d;
}

DIR *fdopendir(int fd)
{
    HANDLE h=rt_file(fd);
    FILE_STANDARD_INFORMATION data;
    if(!h || info(h,&data)) return NULL;
    if(!data.Directory){fail(ENOTDIR);return NULL;}
    DIR *d=calloc(1,sizeof *d);
    if(d){d->descriptor=fd;d->handle=h;}
    return d;
}

int dirfd(DIR *d)
{
    if(!d) return fail(EBADF);
    if(d->commands) return fail(EACCES);
    if(d->descriptor<0){
        /* The single-threaded descriptor table consumes h even on EMFILE.
           Check capacity first so readdir and closedir remain usable. */
        if(!rt_available()) return fail(EMFILE);
        d->descriptor=rt_attach(d->handle,O_RDONLY|O_CLOEXEC);
    }
    return d->descriptor;
}

static struct dirent *read_entry(DIR *d,UNICODE_STRING *part)
{
    if(d->offset==d->bytes){
        IO_STATUS_BLOCK io;
        NTSTATUS s=NtQueryDirectoryFile(d->handle,NULL,NULL,NULL,&io,d->batch,sizeof d->batch,
            (FILE_INFORMATION_CLASS)37,FALSE,NULL,(BOOLEAN)!d->started);
        if((ULONG)s==0x80000006 || (ULONG)s==0xc000000f) return NULL;
        if(s<0){error(s);return NULL;}
        if(s || io.Information<sizeof(DirectoryRecord) || io.Information>sizeof d->batch){
            fail(EIO);
            return NULL;
        }
        d->started=TRUE;
        d->offset=0;
        d->bytes=(ULONG)io.Information;
    }
    DirectoryRecord *r=(DirectoryRecord *)(d->batch+d->offset);
    ULONG remaining=d->bytes-d->offset;
    /* A nonzero next offset must leave room for another aligned header. */
    if(r->next && ((r->next&7) || r->next<sizeof *r || r->next>remaining-sizeof *r)){
        d->offset=d->bytes;
        fail(EIO);
        return NULL;
    }
    ULONG span=r->next?r->next:remaining;
    d->offset+=span;
    WCHAR *name=(WCHAR *)(r+1);
    ULONG bytes,len=r->length;
    if(!len || len>span-sizeof *r || len%2 ||
       RtlUnicodeToUTF8N(d->entry.d_name,sizeof d->entry.d_name-1,&bytes,name,len)!=0){
        fail(EILSEQ);
        return NULL;
    }
    if(part){
        part->Buffer=name;
        part->MaximumLength=part->Length=(USHORT)len;
    }
    d->entry.d_name[bytes]=0;
    d->entry.d_ino=(unsigned long long)r->id;
    /* Directory enumeration is a hint only. A reparse tag or an MSYS
       system file needs a separate no-follow lookup for its actual type. */
    ULONG attr=r->attrs;
    d->entry.d_type=(attr&FILE_ATTRIBUTE_REPARSE_POINT)?DT_UNKNOWN:
        (attr&FILE_ATTRIBUTE_DIRECTORY)?DT_DIR:(attr&FILE_ATTRIBUTE_SYSTEM)?DT_UNKNOWN:DT_REG;
    return &d->entry;
}

static int listed_command(DIR *,UNICODE_STRING *);

struct dirent *readdir(DIR *d)
{
    if(!d){fail(EBADF);return NULL;}
    if(!d->commands) return read_entry(d,NULL);
    int saved=errno;
    UNICODE_STRING part;
    while(read_entry(d,&part)){
        int match=listed_command(d,&part);
        if(match<0) return NULL;
        errno=saved;
        if(match) return &d->entry;
    }
    return NULL;
}

void rewinddir(DIR *d)
{
    if(!d){errno=EBADF;return;}
    d->started=FALSE;
    d->offset=d->bytes=0;
}

int closedir(DIR *d)
{
    if(!d) return fail(EBADF);
    int fd=d->descriptor;
    HANDLE h=d->handle;
    free(d);
    if(fd>=0) return close(fd);
    NTSTATUS s=NtClose(h);
    return s<0?error(s):0;
}

static int mutable_path(const char *name,int directory)
{
    if(!name) return fail(EFAULT);
    size_t i=0;
    while(name[i]) if(++i>=CAP) return fail(ENAMETOOLONG);
    if(!i) return fail(ENOENT);
    if(directory) while(i && (name[i-1]=='/' || name[i-1]=='\\')) --i;
    size_t start=i;
    while(start && name[start-1]!='/' && name[start-1]!='\\') --start;
    if(i==start || (name[start]=='.' && (i==start+1 ||
       (name[start+1]=='.' && i==start+2)))) return fail(EINVAL);
    UNICODE_STRING u;
    if(resolve(name,&u)) return -1;
    return u.Length?0:fail(EACCES);
}

static int mutable_name(const char *name){return mutable_path(name,0);}

/* Recover the current directory name only within a known volume and mount.
   File creation stays anchored to the descriptor even across renames. */
static int directory_path(HANDLE parent,UNICODE_STRING *child)
{
    FsWorkspace *fs=fs_workspace();
    WCHAR *path=fs->path;
    struct { ULONG bytes; WCHAR name[CAP]; } dir;
    IO_STATUS_BLOCK io;
    dev_t volume;
    if(volume_id(parent,-1,&volume)) return -1;
    NTSTATUS s=NtQueryInformationFile(parent,&io,&dir,sizeof dir,(FILE_INFORMATION_CLASS)9);
    if(s) return error(s);
    size_t n=dir.bytes/2;
    if(!n || dir.name[0]!='\\') return fail(EACCES);
    if(n+(child?child->Length/2:0)+8>=CAP) return fail(ENAMETOOLONG);
    copy_units(path+6,dir.name,n);
    size_t end=6+n;
    if(child){
        if(path[end-1]!='\\') path[end++]='\\';
        copy_units(path+end,child->Buffer,child->Length/2);
        end+=child->Length/2;
    }
    path[end]=0;
    for(int slot=NS_ANCHORS-1;slot>=0;slot--){
        dev_t base;
        if(!rt_anchors[slot] || volume_id(rt_anchors[slot],slot,&base) || base!=volume) continue;
        if(select_anchor(slot)) return -1;
        copy_units(path,fs->root,6);
        if(physical_anchor(path+4)!=slot || (slot<NS_DRIVE_FIRST && !ns_match(path,fs->root))) continue;
        return 0;
    }
    return fail(EACCES);
}

int mkfifo(const char *name,mode_t mode)
{
    FsWorkspace *fs=fs_workspace();
    UNICODE_STRING u;
    if(!name) return fail(EFAULT);
    if(mutable_name(name) || resolve(name,&u)) return -1;
    if(!u.Length) return fail(EEXIST);
    FifoTag tag={.mode=mode&~creation_mask&0777};
    memcpy(tag.magic,fifo_magic,sizeof tag.magic);
    if(getrandom(tag.key,sizeof tag.key,0)!=sizeof tag.key) return fail(EIO);
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE,
                          .RootDirectory=fs->rt_root,.ObjectName=&u};
    IO_STATUS_BLOCK io;
    HANDLE h;
    NTSTATUS s=NtCreateFile(&h,FILE_WRITE_DATA|DELETE|SYNCHRONIZE,&oa,&io,NULL,
        FILE_ATTRIBUTE_SYSTEM,0,FILE_CREATE,FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT,NULL,0);
    if(s<0){error(s);return errno==EISDIR?fail(EEXIST):-1;}
    s=NtWriteFile(h,NULL,NULL,NULL,&io,&tag,sizeof tag,NULL,NULL);
    if(s<0 || io.Information!=sizeof tag){
        BOOLEAN remove=TRUE;
        NtSetInformationFile(h,&io,&remove,sizeof remove,(FILE_INFORMATION_CLASS)13);
        NtClose(h);
        return fail(EIO);
    }
    NtClose(h);
    return 0;
}

int symlinkat(const char *target,int fd,const char *name)
{
    FsWorkspace *fs=fs_workspace();
    if(!target || !*target) return fail(EINVAL);
    UNICODE_STRING u;
    HANDLE parent;
    ULONG bytes=0,units;
    while(target[bytes]){
        if(bytes>=CAP-2) return fail(ENAMETOOLONG);
        fs->target_text[bytes]=target[bytes];
        bytes++;
    }
    fs->target_text[bytes]=0;
    if(fd==AT_FDCWD){
        if(mutable_name(name) || resolve(name,&u) || expand_link(&u,u.Length/2) || resolve(name,&u)) return -1;
        parent=fs->rt_root;
    }else{
        if(child_name(fd,name,&parent,&u) || directory_path(parent,&u)) return -1;
        RtlInitUnicodeString(&u,fs->path);
        if(expand_link(&u,u.Length/2)) return -1;
        /* resolve reuses the conversion buffer. */
        if(child_name(fd,name,&parent,&u)) return -1;
    }
    if(RtlUTF8ToUnicodeN(fs->link_data.target,sizeof fs->link_data.target-2,&units,target,bytes)!=0)
        return fail(EILSEQ);
    fs->link_data.target[units/2]=0;
    fs->link_data.bom=0xfeff;
    for(int i=0;i<10;i++) fs->link_data.cookie[i]=magic[i];
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    oa.RootDirectory=parent;
    oa.ObjectName=&u;
    HANDLE h;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtCreateFile(&h,FILE_WRITE_DATA|DELETE|SYNCHRONIZE,&oa,&io,NULL,
        FILE_ATTRIBUTE_SYSTEM,0,FILE_CREATE,FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT,NULL,0);
    if(s<0){error(s);return errno==EISDIR?fail(EEXIST):-1;}
    s=NtWriteFile(h,NULL,NULL,NULL,&io,&fs->link_data,units+14,NULL,NULL);
    if(s<0 || io.Information!=units+14){
        BOOLEAN remove=TRUE;
        NtSetInformationFile(h,&io,&remove,sizeof remove,(FILE_INFORMATION_CLASS)13);
        NtClose(h);
        return fail(EIO);
    }
    NtClose(h);
    return 0;
}

int symlink(const char *target,const char *name){return symlinkat(target,AT_FDCWD,name);}

int mkdir(const char *name,unsigned mode)
{
    (void)mode;
    if(!name) return fail(EFAULT);
    size_t n=0;
    while(name[n]) if(++n>=CAP) return fail(ENAMETOOLONG);
    while(n && (name[n-1]=='/' || name[n-1]=='\\')) --n;
    if(!n) return fail(*name?EACCES:ENOENT);
    size_t start=n;
    while(start && name[start-1]!='/' && name[start-1]!='\\') --start;
    if(name[start]=='.' && (n-start==1 || (n-start==2 && name[start+1]=='.'))){
        struct stat st;
        return stat(name,&st)?-1:fail(EEXIST);
    }
    /* Directory creation accepts trailing separators, unlike unlink and rename. */
    UNICODE_STRING u;
    if(resolve(name,&u)) return -1;
    if(!u.Length) return fail(EEXIST);
    HANDLE h;
    if(acquire(name,&h,FILE_READ_ATTRIBUTES,FILE_CREATE,FILE_DIRECTORY_FILE)) return -1;
    NtClose(h);
    return 0;
}

int mkdirat(int fd,const char *name,unsigned mode)
{
    if(fd==AT_FDCWD || (name && name[0]=='/')) return mkdir(name,mode);
    HANDLE h;
    if(create_child(fd,name,&h,0,FILE_CREATE,FILE_DIRECTORY_FILE)) return -1;
    NtClose(h);
    return 0;
}

/* Like MSYS2, use read-only operation flags only on local NTFS with file IDs.
   Query the volume through the open file to avoid resolving the path again. */
static int local_ntfs_posix(HANDLE h)
{
    IO_STATUS_BLOCK io;
    struct { ULONG type,flags; } device;
    struct { ULONG flags,max,length; WCHAR type[64]; } attrs;
    if(NtQueryVolumeInformationFile(h,&io,&device,sizeof device,4) ||
       device.type!=FILE_DEVICE_DISK || (device.flags&0x10 /* FILE_REMOTE_DEVICE */)) return 0;
    return !NtQueryVolumeInformationFile(h,&io,&attrs,sizeof attrs,5) &&
           (attrs.flags&FILE_SUPPORTS_OPEN_BY_FILE_ID) &&
           attrs.length==4*sizeof(WCHAR) && !memcmp(attrs.type,L"NTFS",attrs.length);
}

int unlinkat(int fd,const char *name,int flags)
{
    if(flags && flags!=AT_REMOVEDIR) return fail(EINVAL);
    if(name && name[0]=='/') fd=AT_FDCWD;
    ULONG options=flags?FILE_DIRECTORY_FILE:FILE_NON_DIRECTORY_FILE;
    HANDLE h;
    if(fd==AT_FDCWD){
        if(mutable_path(name,flags==AT_REMOVEDIR) || acquire(name,&h,DELETE,FILE_OPEN,options)) return -1;
    }else{
        HANDLE parent;
        UNICODE_STRING child;
        if(child_name(fd,name,&parent,&child) || acquire_child(parent,&child,&h,DELETE,options)) return -1;
    }
    IO_STATUS_BLOCK io;
    enum {delete_file=1,posix_semantics=2,ignore_readonly_attribute=0x10};
    ULONG disposition=delete_file|posix_semantics;
    /* Remove only this name. Preserve attributes shared by other hard links. Directories, installation prefixes,
       system files and reparse points retain their existing behavior. */
    FileStat d;
    if(!flags && !prefix_only && !query_stat(h,&d) &&
       (d.attrs&(FILE_ATTRIBUTE_READONLY|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_REPARSE_POINT|
                 FILE_ATTRIBUTE_DIRECTORY))==FILE_ATTRIBUTE_READONLY && local_ntfs_posix(h))
        disposition|=ignore_readonly_attribute;
    NTSTATUS s=NtSetInformationFile(h,&io,&disposition,sizeof disposition,(FILE_INFORMATION_CLASS)64);
    NtClose(h);
    if((ULONG)s==0xc0000121) return fail(EACCES); /* STATUS_CANNOT_DELETE */
    return s<0?error(s):0;
}

int remove(const char *name)
{
    struct stat st;
    if(lstat(name,&st)) return -1;
    return unlinkat(AT_FDCWD,name,S_ISDIR(st.st_mode)?AT_REMOVEDIR:0);
}

int unlink(const char *name){return unlinkat(AT_FDCWD,name,0);}
int rmdir(const char *name){return unlinkat(AT_FDCWD,name,AT_REMOVEDIR);}

static int name_handle(HANDLE h,int fd,const char *dest,int hardlink)
{
    FsWorkspace *fs=fs_workspace();
    struct {
        ULONG flags;
        HANDLE parent;
        ULONG bytes;
        WCHAR leaf[256];
    } change={0};
    UNICODE_STRING u;
    HANDLE parent;
    if(fd==AT_FDCWD){
        if(mutable_name(dest) || resolve(dest,&u)) return -1;
        parent=fs->rt_root;
    }else if(child_name(fd,dest,&parent,&u)) return -1;
    size_t n=u.Length/2,start=n;
    while(start && u.Buffer[start-1]!='\\') --start;
    if(n==start || n-start>255) return fail(EINVAL);
    /* Let the kernel replace atomically while enforcing DELETE, target attribute access and sharing checks. */
    enum {replace_existing=1,posix_semantics=2,ignore_readonly_attribute=0x40};
    change.flags=hardlink?0:replace_existing|posix_semantics;
    if(!hardlink && !prefix_only && local_ntfs_posix(h))
        change.flags|=ignore_readonly_attribute;
    change.bytes=(ULONG)(n-start)*2;
    copy_units(change.leaf,u.Buffer+start,n-start);
    change.parent=parent;
    IO_STATUS_BLOCK io;
    if(start){
        u.Length=(USHORT)((start-1)*2);
        u.MaximumLength=u.Length;
        OBJECT_ATTRIBUTES oa={0};
        oa.Length=sizeof oa;
        oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
        oa.RootDirectory=parent;
        oa.ObjectName=&u;
        NTSTATUS s=NtOpenFile(&change.parent,FILE_TRAVERSE,&oa,&io,FILE_SHARE_READ|FILE_SHARE_WRITE,FILE_DIRECTORY_FILE);
        if(s<0) return error(s);
    }
    NTSTATUS s=NtSetInformationFile(h,&io,&change,sizeof change,(FILE_INFORMATION_CLASS)(hardlink?11:65));
    /* Older filesystems may not implement FileRenameInformationEx.
       Never retry access or sharing failures. */
    if(!hardlink && ((ULONG)s==0xc0000003 || (ULONG)s==0xc00000bb)){
        change.flags=replace_existing;
        s=NtSetInformationFile(h,&io,&change,sizeof change,(FILE_INFORMATION_CLASS)10);
    }
    if(start) NtClose(change.parent);
    return s<0?error(s):0;
}

int linkat(int srcfd,const char *source,int dstfd,const char *dest,int flags)
{
    if(srcfd!=AT_FDCWD || (flags&~AT_SYMLINK_FOLLOW)) return fail(ENOTSUP);
    if(mutable_name(source)) return -1;
    HANDLE h;
    if(acquire_mode(source,&h,DELETE|FILE_READ_ATTRIBUTES,FILE_OPEN,FILE_NON_DIRECTORY_FILE,0)) return -1;
    int rc=system_file(h)?fail(EACCES):name_handle(h,dstfd,dest,1);
    NtClose(h);
    return rc;
}

int link(const char *source,const char *dest){return linkat(AT_FDCWD,source,AT_FDCWD,dest,0);}

int renameat(int srcfd,const char *source,int dstfd,const char *dest)
{
    if(source && source[0]=='/') srcfd=AT_FDCWD;
    if(dest && dest[0]=='/') dstfd=AT_FDCWD;
    if(prefix_only && (srcfd!=AT_FDCWD || dstfd!=AT_FDCWD)) return fail(EACCES);
    HANDLE h;
    if(srcfd==AT_FDCWD){
        if(mutable_name(source) || acquire(source,&h,DELETE,FILE_OPEN,0)) return -1;
    }else{
        HANDLE parent;
        UNICODE_STRING child;
        if(child_name(srcfd,source,&parent,&child) || acquire_child(parent,&child,&h,DELETE,0)) return -1;
    }
    int rc=name_handle(h,dstfd,dest,0);
    NtClose(h);
    return rc;
}

int rename(const char *source,const char *dest){return renameat(AT_FDCWD,source,AT_FDCWD,dest);}

char *rt_realpath(const char *name,char *buf,size_t size)
{
    FsWorkspace *fs=fs_workspace();
    HANDLE h;
    if(acquire(name,&h,FILE_READ_ATTRIBUTES,FILE_OPEN,0)) return NULL;
    NtClose(h);
    size_t n=0;
    while(fs->path[4+n]) n++;
    return display_path(buf,size,fs->path+4,n,fs->active);
}


static int volume_mount(struct statvfs *out)
{
    FsWorkspace *fs=fs_workspace();
    out->f_mntfromname[0]=(char)fs->root[4];
    out->f_mntfromname[1]=':';
    return display_path(out->f_mntonname,sizeof out->f_mntonname,fs->root+4,fs->rootlen-4,fs->active)?0:-1;
}

/* Query the filesystem through the same confined handle as stat. NT's
   allocation units account for quotas. There is no fixed inode pool. */
static int volume_stats(HANDLE h,int anchor,struct statvfs *out)
{
    IO_STATUS_BLOCK io;
    struct { LONGLONG total,available,free; ULONG sectors,bytes; } size;
    struct { ULONG flags,max,length; WCHAR type[64]; } attrs;
    NTSTATUS status=NtQueryVolumeInformationFile(h,&io,&size,sizeof size,7);
    if(!status) status=NtQueryVolumeInformationFile(h,&io,&attrs,sizeof attrs,5);
    struct { ULONG type,characteristics; } device;
    if(!status) status=NtQueryVolumeInformationFile(h,&io,&device,sizeof device,4);
    dev_t id;
    if(status) return error(status);
    if(volume_id(h,anchor,&id)) return -1;
    if(attrs.length>sizeof attrs.type || !size.sectors || !size.bytes) return fail(EIO);
    *out=(struct statvfs){0};
    ULONG n;
    if(RtlUnicodeToUTF8N(out->f_fstypename,sizeof out->f_fstypename-1,&n,attrs.type,attrs.length))
        return fail(EILSEQ);
    out->f_bsize=out->f_frsize=(ULONGLONG)size.sectors*size.bytes;
    out->f_blocks=(ULONGLONG)size.total;
    out->f_bfree=(ULONGLONG)size.free;
    out->f_bavail=(ULONGLONG)size.available;
    out->f_files=out->f_ffree=out->f_favail=UINT64_MAX;
    out->f_namemax=attrs.max;
    if(attrs.flags&0x80000) out->f_flag|=ST_RDONLY; /* FILE_READ_ONLY_VOLUME */
    if(!(device.characteristics&0x10)) out->f_flag|=MNT_LOCAL; /* FILE_REMOTE_DEVICE */
    out->f_fsid=id;
    return anchor<0?0:volume_mount(out);
}

int statvfs(const char *name,struct statvfs *out)
{
    if(!out) return fail(EFAULT);
    HANDLE h;
    if(acquire(name,&h,FILE_READ_ATTRIBUTES,FILE_OPEN,0)) return -1;
    int rc=volume_stats(h,fs_workspace()->active,out);
    NtClose(h);
    return rc;
}

int fstatvfs(int fd,struct statvfs *out)
{
    if(!out) return fail(EFAULT);
    HANDLE h=rt_file(fd);
    if(!h) return -1;
    /* A renamed or unlinked descriptor may have no recoverable mount name.
       Use the descriptor itself for all volume queries, including its serial. */
    if(volume_stats(h,-1,out)) return -1;
    return directory_path(h,NULL)?0:volume_mount(out);
}

int getmntinfo(struct statvfs **list,int flags)
{
    static struct statvfs mounts[NS_MOUNTS+1];
    if(!list || flags!=MNT_NOWAIT) return fail(EINVAL);
    if(init_dir()) return -1;
    int count=0;
    for(ULONG i=0;i<rt_mounts.count;i++){
        const NsMount *m=&rt_mounts.entry[i];
        size_t n=0;
        while(m->base[n]) n++;
        char key[4*NS_POINT];
        if(!display_path(key,sizeof key,m->base,n,(int)i+1)) return -1;
        if(!statvfs(key,&mounts[count])) count++;
    }
    if(!count){
        if(statvfs(".",&mounts[0])) return -1;
        count++;
    }
    *list=mounts;
    return count;
}
static int set_cwd(void)
{
    FsWorkspace *fs=fs_workspace();
    size_t length=0;
    while(fs->path[4+length]) length++;
    RtlAcquireSRWLockExclusive(&cwd_lock);
    copy_units(cwd,fs->path+4,length+1);
    used=length;
    location=fs->active;
    RtlReleaseSRWLockExclusive(&cwd_lock);
    return 0;
}

int chdir(const char *name)
{
    if(null_name(name)) return fail(ENOTDIR);
    HANDLE h;
    if(acquire(name,&h,FILE_TRAVERSE,FILE_OPEN,FILE_DIRECTORY_FILE)) return -1;
    NtClose(h);
    return set_cwd();
}

int fchdir(int fd)
{
    FsWorkspace *fs=fs_workspace();
    HANDLE parent=rt_file(fd),check;
    FILE_STANDARD_INFORMATION data;
    if(!parent || info(parent,&data)) return -1;
    if(!data.Directory) return fail(ENOTDIR);
    if(directory_path(parent,NULL)) return -1;
    ULONG n,len=0;
    while(fs->path[4+len]) len++;
    if(RtlUnicodeToUTF8N(fs->expanded,CAP-1,&n,fs->path+4,len*2)!=0)
        return fail(ENAMETOOLONG);
    fs->expanded[n]=0;
    if(acquire_mode(fs->expanded,&check,FILE_TRAVERSE|FILE_READ_ATTRIBUTES,FILE_OPEN,FILE_DIRECTORY_FILE,0))
        return -1;
    ino_t before,after;
    if(file_id(parent,&before)){NtClose(check);return -1;}
    int rc=file_id(check,&after);
    NtClose(check);
    if(rc) return -1;
    return before==after?set_cwd():fail(EACCES);
}

off_t lseek(int fd,off_t offset,int origin)
{
    if(rt_is_null(fd)) return origin==SEEK_SET || origin==SEEK_CUR || origin==SEEK_END?0:fail(EINVAL);
    HANDLE h=rt_file(fd);
    if(!h) return -1;
    IO_STATUS_BLOCK io;
    LARGE_INTEGER pos={0};
    NTSTATUS s;
    if(origin==SEEK_CUR){
        s=NtQueryInformationFile(h,&io,&pos,sizeof pos,FilePositionInformation);
        if(s<0) return error(s);
        if(!offset) return pos.QuadPart;
    }else if(origin==SEEK_END){
        FILE_STANDARD_INFORMATION data;
        if(info(h,&data)) return -1;
        pos=data.EndOfFile;
    }else if(origin!=SEEK_SET) return fail(EINVAL);
    if(offset< -pos.QuadPart) return fail(EINVAL);
    if(offset>INT64_MAX-pos.QuadPart) return fail(EOVERFLOW);
    pos.QuadPart+=offset;
    s=NtSetInformationFile(h,&io,&pos,sizeof pos,FilePositionInformation);
    return s<0?error(s):pos.QuadPart;
}


void rt_lock_cwd(void){RtlAcquireSRWLockExclusive(&cwd_lock);}
void rt_unlock_cwd(int child)
{
    /* Other waiters belong to the parent. A clone has only its main thread. */
    if(child) cwd_lock=(SRWLOCK){0};
    else RtlReleaseSRWLockExclusive(&cwd_lock);
}

void rt_unlock_image(void)
{
    FsWorkspace *fs=fs_workspace();
    while(fs->lock_count) NtClose(fs->image_locks[--fs->lock_count]);
}

/* An explicit shell launch exposes only Native commands next to the running
   image. No environment path, arbitrary data access or inherited directory
   capability. Both discovery and execution use the same locked image walk. */
NTSYSAPI BOOLEAN NTAPI RtlEqualUnicodeString(PCUNICODE_STRING,PCUNICODE_STRING,BOOLEAN);
static int exe_suffix(const char *leaf,size_t n)
{
    return n>4 && leaf[n-4]=='.' && (leaf[n-3]|32)=='e' &&
           (leaf[n-2]|32)=='x' && (leaf[n-1]|32)=='e';
}

static int command_chars(const char *leaf,size_t n)
{
    for(size_t i=0;i<n;i++){
        unsigned char c=(unsigned char)leaf[i];
        if(!((c>='a' && c<='z') || (c>='A' && c<='Z') ||
             (c>='0' && c<='9') || c=='-' || c=='_')) return 0;
    }
    return 1;
}

const WCHAR *rt_shell_command(const char *leaf)
{
    if(!rt_mounts.count || !leaf) return NULL;
    size_t n=strlen(leaf);
    if(exe_suffix(leaf,n)) n-=4;
    if(n==4 && !memcmp(leaf,"fish",4)) return L"fish";
    if((n==4 && !memcmp(leaf,"bash",4)) || (n==2 && !memcmp(leaf,"sh",2))) return L"bash";
    return NULL;
}

/* A null leaf requests the directory itself, never an empty executable. */
static int command_name(const char *leaf,UNICODE_STRING *u,int *same)
{
    FsWorkspace *fs=fs_workspace();
    WCHAR *path=fs->path;
    size_t n=0;
    if(leaf){
        while(leaf[n]){
            if(n>=68) return fail(ENAMETOOLONG);
            ++n;
        }
        if(exe_suffix(leaf,n)) n-=4;
        if(rt_shell_command(leaf)){
            /* The Win32 entry point and the Native shell share one module.
               Native exec loads that module through the installed worker. */
            leaf="nxworker";
            n=8;
        }
        if(!n || n>64) return fail(ENOENT);
        if(!command_chars(leaf,n)) return fail(EACCES);
    }
    if(init_dir()) return -1;
    if(!rt_shell_image) return fail(EACCES);
    const WCHAR *self=rt_shell_image->Buffer;
    if(!drive_letter(self[0]) || self[1]!=':' || self[2]!='\\') return fail(EACCES);
    size_t pos=rt_shell_image->Length/2;
    while(pos && self[pos-1]!='\\') --pos;
    if(pos<8 || self[pos-5]!='\\' || (self[pos-4]|32)!='b' ||
       (self[pos-3]|32)!='i' || (self[pos-2]|32)!='n') return fail(EACCES);
    if(4+pos+n+5>CAP) return fail(ENAMETOOLONG);
    copy_units(path,L"\\??\\",4);
    copy_units(path+4,self,pos);
    pos+=4;
    if(!leaf){
        path[pos-1]=0;
        RtlInitUnicodeString(u,path);
        return 0;
    }
    for(size_t i=0;i<n;i++) path[pos+i]=(WCHAR)(unsigned char)leaf[i];
    if(reserved(path+pos,n)) return fail(EACCES);
    copy_units(path+pos+n,L".exe",5);
    RtlInitUnicodeString(u,path);
    if(same){
        UNICODE_STRING target;
        RtlInitUnicodeString(&target,path+4);
        *same=RtlEqualUnicodeString(rt_shell_image,&target,TRUE);
    }
    return 0;
}

static int check_image(HANDLE h,WORD subsystem)
{
    FILE_STANDARD_INFORMATION data;
    if(info(h,&data)) return -1;
    if(data.links!=1) return fail(EACCES);
    int system=system_file(h);
    if(system) return system>0?fail(EACCES):-1;
    IMAGE_DOS_HEADER mz;
    IMAGE_NT_HEADERS64 pe;
    IO_STATUS_BLOCK io;
    LARGE_INTEGER off={0};
    if(NtReadFile(h,NULL,NULL,NULL,&io,&mz,sizeof mz,&off,NULL)!=0 ||
       io.Information!=sizeof mz || mz.e_magic!=IMAGE_DOS_SIGNATURE ||
       mz.e_lfanew<(LONG)sizeof mz || mz.e_lfanew>1024*1024 ||
       (off.QuadPart=mz.e_lfanew,
       NtReadFile(h,NULL,NULL,NULL,&io,&pe,sizeof pe,&off,NULL))!=0 ||
       io.Information!=sizeof pe || pe.Signature!=IMAGE_NT_SIGNATURE ||
       pe.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
       !(pe.FileHeader.Characteristics&IMAGE_FILE_EXECUTABLE_IMAGE) ||
       (pe.FileHeader.Characteristics&IMAGE_FILE_DLL) ||
       pe.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
       pe.OptionalHeader.Subsystem!=subsystem) return fail(ENOEXEC);
    return 0;
}

static int image_file(HANDLE h){return check_image(h,IMAGE_SUBSYSTEM_NATIVE);}

/* Only the mounted SDK has a supervising Windows console host. */
int rt_console_image(const char *name,WCHAR *out,struct stat *st)
{
    FsWorkspace *fs=fs_workspace();
    WCHAR *input=fs->input;
    if(prefix_only || !rt_mounts.count || !rt_shell_image || !name || installed(name) || null_name(name)) return 0;
    size_t n=strlen(name);
    if(!n || n>=MAX_PATH || init_dir()) return 0;
    WCHAR target[MAX_PATH+4];
    UNICODE_STRING u;
    if(name[0]=='/' && drive_letter(name[1]) && name[2]=='/'){
        /* A drive path may be outside the mounted tree. Only query a
           non-reparse executable here, never expose a filesystem handle. */
        ULONG count;
        if(convert(name,(ULONG)n,&count) || count>=MAX_PATH) return 0;
        copy_units(target,L"\\??\\",4);
        target[4]=drive_letter(input[1]);
        target[5]=':';
        for(ULONG i=2;i<count;i++){
            WCHAR c=input[i];
            if(c=='/' && (i+1==count || input[i+1]=='/' || (input[i+1]=='.' &&
                (i+2==count || input[i+2]=='/' || (input[i+2]=='.' &&
                (i+3==count || input[i+3]=='/')))))) return 0;
            if(c<32 || c==':' || c=='\\' || c=='?' || c=='*') return 0;
            target[i+4]=c=='/'?'\\':c;
        }
        n=count+4;
        target[n]=0;
    }else{
        if(resolve(name,&u)) return 0;
        n=0;
        while(fs->path[n]) if(++n>=ARRAYSIZE(target)) return 0;
        copy_units(target,fs->path,n+1);
    }
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE,.ObjectName=&u};
    HANDLE h;
    IO_STATUS_BLOCK io;
    RtlInitUnicodeString(&u,target);
    if(!ns_exe_suffix(target,(ULONG)n)){
        if(n+4>=ARRAYSIZE(target)) return 0;
        NTSTATUS status=NtOpenFile(&h,FILE_READ_ATTRIBUTES,&oa,&io,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0);
        if(!status){NtClose(h);return 0;}
        if((ULONG)status!=0xc0000034) return 0;
        copy_units(target+n,L".exe",5);
        n+=4;
        RtlInitUnicodeString(&u,target);
    }
    if(NtOpenFile(&h,FILE_READ_ATTRIBUTES|FILE_READ_DATA|FILE_EXECUTE|SYNCHRONIZE,&oa,&io,
                  FILE_SHARE_READ,FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT)<0) return 0;
    int ok=!check_image(h,IMAGE_SUBSYSTEM_WINDOWS_CUI);
    if(ok && st) ok=!metadata(h,st,NULL);
    if(ok && out) copy_units(out,target+4,n-3);
    NtClose(h);
    return ok;
}

static int lock_path(UNICODE_STRING u,int command,ULONG directory_access)
{
    FsWorkspace *fs=fs_workspace();
    size_t n=u.Length/2;
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    oa.RootDirectory=command?NULL:fs->rt_root;
    size_t start=0;
    IO_STATUS_BLOCK io;
    /* A command starts with a fixed absolute NT drive prefix. Lock every
       directory component against renames before using its child. */
    for(size_t i=command?7:0;i<=n;i++){
        if(i<n && u.Buffer[i]!='\\') continue;
        if(fs->lock_count>=65){rt_unlock_image();return fail(ENAMETOOLONG);}
        UNICODE_STRING part;
        part.Buffer=u.Buffer+start;
        part.MaximumLength=part.Length=(USHORT)((i-start)*2);
        oa.ObjectName=&part;
        HANDLE h;
        int file=i==n && !directory_access;
        ULONG access=i<n?FILE_TRAVERSE:(file?FILE_EXECUTE|FILE_READ_DATA:directory_access);
        NTSTATUS s=NtOpenFile(&h,FILE_READ_ATTRIBUTES|SYNCHRONIZE|access,&oa,&io,
            file?FILE_SHARE_READ:FILE_SHARE_READ|FILE_SHARE_WRITE,
            FILE_SYNCHRONOUS_IO_NONALERT|(file?FILE_NON_DIRECTORY_FILE:FILE_DIRECTORY_FILE));
        if(s<0){rt_unlock_image();return error(s);}
        fs->image_locks[fs->lock_count++]=h;
        if(file && image_file(h)){rt_unlock_image();return -1;}
        oa.RootDirectory=h;
        start=i+1;
    }
    return 0;
}

static int open_bin(HANDLE *out,ULONG access)
{
    FsWorkspace *fs=fs_workspace();
    UNICODE_STRING u;
    if(command_name(NULL,&u,NULL) || lock_path(u,1,access)) return -1;
    *out=fs->image_locks[--fs->lock_count];
    rt_unlock_image();
    return 0;
}

/* Only after an exact .exe miss. Reject directories, aliases and links.
   Probe through the mount with the caller's existing read and execute rights. */
int rt_bin_script(const char *name,struct stat *st)
{
    if(!rt_mounts.count || !installed(name) || bin_directory(name)) return 0;
    const char *leaf=bin_alias(name)+5;
    size_t n=strlen(leaf);
    if(!n || n>64 || !command_chars(leaf,n)) return 0;
    HANDLE h;
    if(acquire_mode(name,&h,FILE_READ_ATTRIBUTES|FILE_READ_DATA|FILE_EXECUTE,
                    FILE_OPEN,FILE_NON_DIRECTORY_FILE,0)) return -1;
    FileStat d;
    int kind=-1;
    if(!query_stat(h,&d)){
        if(d.links!=1 || (d.attrs&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_REPARSE_POINT)) ||
           !(kind=script_header(h))) kind=fail(EACCES);
        else if(st){
            if(metadata(h,st,NULL)) kind=-1;
            else st->st_mode|=0100;
        }
    }
    NtClose(h);
    return kind;
}

/* Check candidates relative to the directory already opened for listing.
   Never use a hint or a cached result to authorize subsequent execution. */
/* The generic worker cannot establish that a shell is installed. Pin the
   command and its module under the same directory lock as the worker. */
static int lock_shell(FsWorkspace *fs,const WCHAR *shell)
{
    if(fs->lock_count<2 || fs->lock_count>65) return fail(EACCES);
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.RootDirectory=fs->image_locks[fs->lock_count-2],
                          .Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE};
    HANDLE pair[2];
    for(int i=0;i<2;i++){
        WCHAR file[12];
        copy_units(file,shell,4);
        copy_units(file+4,i?L".exe":L".nx.dll",i?5:8);
        UNICODE_STRING part;
        RtlInitUnicodeString(&part,file);
        oa.ObjectName=&part;
        IO_STATUS_BLOCK io;
        NTSTATUS s=NtOpenFile(&pair[i],FILE_READ_ATTRIBUTES|FILE_EXECUTE|FILE_READ_DATA|SYNCHRONIZE,
            &oa,&io,FILE_SHARE_READ,FILE_SYNCHRONOUS_IO_NONALERT|FILE_NON_DIRECTORY_FILE);
        if(s<0) return error(s);
        fs->image_locks[fs->lock_count++]=pair[i];
    }
    if(check_image(pair[1],IMAGE_SUBSYSTEM_WINDOWS_CUI)) return -1;
    return nx_valid_pair(pair[1],pair[0])?0:fail(ENOEXEC);
}

static int listed_command(DIR *d,UNICODE_STRING *part)
{
    size_t n=part->Length/sizeof(WCHAR);
    char *leaf=d->entry.d_name;
    if(d->entry.d_type!=DT_REG || !n || n>68) return 0;
    for(size_t i=0;i<n;i++) if(part->Buffer[i]>127 || !part->Buffer[i]) return 0;
    if(!exe_suffix(leaf,n)){
        if(!rt_mounts.count || n>64 || !command_chars(leaf,n) || reserved(part->Buffer,n)) return 0;
        char name[70]="/bin/";
        memcpy(name+5,leaf,n+1);
        UNICODE_STRING image,dos,dir;
        if(!rt_lock_image(name,&image,&dos,&dir,NULL)){rt_unlock_image();return 0;}
        return errno==ENOENT && rt_bin_script(name,NULL)>0;
    }
    if(n<=4 || !command_chars(leaf,n-4) || reserved(part->Buffer,n-4)) return 0;
    if(rt_shell_command(leaf)){
        char name[74]="/bin/";
        memcpy(name+5,leaf,n+1);
        UNICODE_STRING image,dos,dir;
        if(rt_lock_image(name,&image,&dos,&dir,NULL)) return 0;
        rt_unlock_image();
        leaf[n-4]=0;
        return 1;
    }
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    oa.RootDirectory=d->handle;
    oa.ObjectName=part;
    HANDLE h;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtOpenFile(&h,FILE_READ_ATTRIBUTES|FILE_EXECUTE|FILE_READ_DATA|SYNCHRONIZE,
        &oa,&io,FILE_SHARE_READ,FILE_SYNCHRONOUS_IO_NONALERT|FILE_NON_DIRECTORY_FILE);
    if(s<0) error(s);
    else{
        int rc=image_file(h);
        NtClose(h);
        if(!rc){
            leaf[n-4]=0;
            return 1;
        }
    }
    if(errno==EACCES || errno==ENOEXEC || errno==ENOENT || errno==EISDIR || errno==EBUSY) return 0;
    return -1;
}

int rt_lock_image(const char *name,UNICODE_STRING *image,UNICODE_STRING *dos,UNICODE_STRING *dir,int *same)
{
    FsWorkspace *fs=fs_workspace();
    UNICODE_STRING u;
    int command=installed(name);
    if(same) *same=0;
    if(bin_directory(name)) return fail(EACCES);
    if(command?command_name(bin_alias(name)+5,&u,same):resolve(name,&u)) return -1;
    size_t n=u.Length/2;
    if(n<5 || u.Buffer[n-4]!='.' || (u.Buffer[n-3]|32)!='e' ||
       (u.Buffer[n-2]|32)!='x' || (u.Buffer[n-1]|32)!='e') return fail(ENOEXEC);
    if(lock_path(u,command,0)) return -1;
    const WCHAR *shell=command?rt_shell_command(bin_alias(name)+5):NULL;
    if(shell && lock_shell(fs,shell)){rt_unlock_image();return -1;}
    RtlInitUnicodeString(image,fs->path);
    RtlInitUnicodeString(dos,fs->path+4);
    RtlInitUnicodeString(dir,fs->cwd);
    return 0;
}

static int command_info(const char *name,struct stat *st,int mode)
{
    FsWorkspace *fs=fs_workspace();
    if(bin_directory(name)){
        HANDLE bin;
        if(open_bin(&bin,FILE_READ_ATTRIBUTES)) return -1;
        int rc=st?metadata(bin,st,NULL):0;
        NtClose(bin);
        return rc;
    }
    const char *leaf=bin_alias(name)+5;
    if(!rt_shell_command(leaf)){
        /* A metadata query needs just the file handle. Reject reparse points
           on the entire NT path. Execution still pins every path component. */
        UNICODE_STRING path;
        if(command_name(leaf,&path,NULL)) return -1;
        OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.ObjectName=&path,
                              .Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE};
        IO_STATUS_BLOCK io;
        HANDLE h;
        NTSTATUS s=NtOpenFile(&h,FILE_READ_ATTRIBUTES|FILE_EXECUTE|FILE_READ_DATA|SYNCHRONIZE,
            &oa,&io,FILE_SHARE_READ,FILE_SYNCHRONOUS_IO_NONALERT|FILE_NON_DIRECTORY_FILE);
        if(s<0){
            error(s);
            if(errno!=ENOENT || rt_bin_script(name,st)<=0) return -1;
            return mode&W_OK?fail(EACCES):0;
        }
        int rc=image_file(h);
        if(!rc && st) rc=metadata(h,st,NULL);
        NtClose(h);
        return !rc && (mode&(R_OK|W_OK))?fail(EACCES):rc;
    }
    UNICODE_STRING image,dos,dir;
    if(rt_lock_image(name,&image,&dos,&dir,NULL)){
        if(errno!=ENOENT || rt_bin_script(name,st)<=0) return -1;
        return mode&W_OK?fail(EACCES):0;
    }
    int rc=st?metadata(fs->image_locks[fs->lock_count-1],st,NULL):0;
    rt_unlock_image();
    return mode&(R_OK|W_OK)?fail(EACCES):rc;
}
#endif

#ifndef NIXSPAN_HOSTED_FILES
#include <sys/random.h>
#include <utime.h>
API NtFlushBuffersFile(HANDLE,PIO_STATUS_BLOCK);
API NtQueryInformationToken(HANDLE,TOKEN_INFORMATION_CLASS,PVOID,ULONG,PULONG);
API NtQuerySecurityObject(HANDLE,SECURITY_INFORMATION,PSECURITY_DESCRIPTOR,ULONG,PULONG);
API RtlGetOwnerSecurityDescriptor(PSECURITY_DESCRIPTOR,PSID *,PBOOLEAN);
NTSYSAPI BOOLEAN NTAPI RtlEqualSid(PSID,PSID);
API RtlCreateAcl(PACL,ULONG,ULONG);
API RtlAddAccessAllowedAce(PACL,ULONG,ACCESS_MASK,PSID);
API RtlCreateSecurityDescriptor(PSECURITY_DESCRIPTOR,ULONG);
API RtlSetDaclSecurityDescriptor(PSECURITY_DESCRIPTOR,BOOLEAN,PACL,BOOLEAN);

/* This only narrows Nixspan path resolution for the current tool. It neither
   replaces the access token nor grants any rights on the installation.
   Keep the verified root as the only anchor, even for custom fstab entries
   and absolute drive paths. Every ordinary open still checks NT access. */
int nixspan_enter_user_prefix(void)
{
    FsWorkspace *fs=fs_workspace();
    if(prefix_only) return 0;
    if(!rt_mounts.count || rt_mounts.entry[0].key[0]!='/' || rt_mounts.entry[0].key[1])
        return fail(EACCES);
    HANDLE h;
    if(acquire_mode("/",&h,READ_CONTROL|FILE_TRAVERSE,FILE_OPEN,FILE_DIRECTORY_FILE,0)) return -1;
    union { TOKEN_USER token; BYTE bytes[256]; } user;
    union { SECURITY_DESCRIPTOR sd; BYTE bytes[512]; } security;
    ULONG bytes;
    PSID owner=NULL;
    BOOLEAN inherited;
    int allowed=fs->active==1 &&
        NtQueryInformationToken((HANDLE)(LONG_PTR)-4,TokenUser,&user,sizeof user,&bytes)==0 &&
        NtQuerySecurityObject(h,OWNER_SECURITY_INFORMATION,&security,sizeof security,&bytes)==0 &&
        RtlGetOwnerSecurityDescriptor(&security,&owner,&inherited)==0 && owner &&
        RtlEqualSid(owner,user.token.User.Sid);
    NtClose(h);
    if(!allowed) return fail(EACCES);
    rt_mounts.count=1;
    prefix_only=1;
    return set_cwd();
}

/* Never follow a reparse point, simulated link or multiply-linked file. */
static int prefix_file(const char *name,ULONG access,ULONG share,HANDLE *out)
{
    FsWorkspace *fs=fs_workspace();
    if(!prefix_only || !name || name[0]!='/') return fail(EACCES);
    UNICODE_STRING u;
    if(resolve(name,&u)) return -1;
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa,&u,OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE,fs->rt_root,NULL);
    IO_STATUS_BLOCK io;
    HANDLE h;
    NTSTATUS s=NtOpenFile(&h,access|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&oa,&io,
        share,FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
    if(s<0) return error(s);
    FileStat d;
    ULONG reject=FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_SYSTEM;
    if(access&DELETE) reject|=FILE_ATTRIBUTE_READONLY;
    if(query_stat(h,&d) || d.links!=1 || (d.attrs&reject)){
        NtClose(h);
        return fail(EACCES);
    }
    *out=h;
    return 0;
}

/* Deny writers and renames for the lifetime of a verified input. */
int nixspan_open_pinned(const char *name)
{
    HANDLE h;
    if(prefix_file(name,FILE_READ_DATA,FILE_SHARE_READ,&h)) return -1;
    return rt_attach(h,O_RDONLY|O_CLOEXEC);
}

/* Check actual NT rights and active readers before beginning a batch.
   FILE_OPEN does not alter data. A later replacement still checks access. */
int nixspan_check_replace(const char *name)
{
    HANDLE h;
    if(prefix_file(name,FILE_WRITE_DATA|DELETE,0,&h)) return -1;
    NtClose(h);
    return 0;
}

int fsync(int fd)
{
    HANDLE h=rt_file(fd);
    if(!h) return -1;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtFlushBuffersFile(h,&io);
    return s<0?error(s):0;
}

/* Flush the existing descriptor. Windows also commits its metadata. */
int fdatasync(int fd){return fsync(fd);}

int ftruncate(int fd,off_t length)
{
    if(length<0) return fail(EINVAL);
    HANDLE h=rt_file(fd);
    if(!h) return -1;
    FILE_STANDARD_INFORMATION d;
    if(info(h,&d)) return -1;
    if(d.Directory || d.links!=1) return fail(EACCES);
    if((fcntl(fd,F_GETFL)&O_ACCMODE)==O_RDONLY) return fail(EBADF);
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtSetInformationFile(h,&io,&length,sizeof length,(FILE_INFORMATION_CLASS)20);
    return s<0?error(s):0;
}

int utime(const char *path_name,const struct utimbuf *t)
{
    struct timespec times[2];
    if(t){
        times[0]=(struct timespec){t->actime,0};
        times[1]=(struct timespec){t->modtime,0};
    }
    return utimensat(AT_FDCWD,path_name,t?times:NULL,0);
}

ssize_t getrandom(void *dst,size_t n,unsigned flags)
{
    if(flags&~(unsigned)GRND_NONBLOCK) return fail(EINVAL);
    if(!n) return 0;
    if(!dst) return fail(EFAULT);
    UNICODE_STRING name;
    RtlInitUnicodeString(&name,L"\\Device\\KsecDD");
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa,&name,OBJ_CASE_INSENSITIVE,NULL,NULL);
    HANDLE h;
    IO_STATUS_BLOCK io;
    if(NtOpenFile(&h,SYNCHRONIZE,&oa,&io,FILE_SHARE_READ|FILE_SHARE_WRITE,
                  FILE_SYNCHRONOUS_IO_NONALERT|FILE_NON_DIRECTORY_FILE)!=0) return fail(EIO);
    ULONG size=n>65536?65536:(ULONG)n;
    NTSTATUS s=NtDeviceIoControlFile(h,NULL,NULL,NULL,&io,0x390004,NULL,0,dst,size);
    NtClose(h);
    if(s!=0 || io.Information!=size) return fail(EIO);
    return (ssize_t)size;
}


/* On noacl volumes the Windows security descriptor remains authoritative.
   Validate existence and traversal, without acquiring WRITE_OWNER. */
int chown(const char *name,uid_t user,gid_t group)
{
    (void)user;
    (void)group;
    struct stat st;
    return stat(name,&st);
}

int lchown(const char *name,uid_t user,gid_t group)
{
    (void)user;
    (void)group;
    struct stat st;
    return lstat(name,&st);
}

int fchown(int fd,uid_t user,gid_t group)
{
    (void)user;
    (void)group;
    struct stat st;
    return fstat(fd,&st);
}

int fchownat(int fd,const char *name,uid_t user,gid_t group,int flags)
{
    /* Match chown and lchown. Numeric IDs never name Windows accounts. */
    (void)user;
    (void)group;
    struct stat st;
    return fstatat(fd,name,&st,flags);
}

/* Only set the Windows read-only attribute. Never rewrite a security descriptor. */
static int change_mode(HANDLE h,mode_t mode)
{
    FileStat d;
    int rc=query_stat(h,&d);
    if(!rc && ((d.attrs&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_SYSTEM)) ||
       (!(d.attrs&FILE_ATTRIBUTE_DIRECTORY) && d.links!=1))) rc=fail(EACCES);
    if(!rc && !(d.attrs&FILE_ATTRIBUTE_DIRECTORY)){
        /* Avoid requesting an attribute write when the state already matches.
           A real change still requires FILE_WRITE_ATTRIBUTES on this handle. */
        if(!!(d.attrs&FILE_ATTRIBUTE_READONLY)==!(mode&0222)) return 0;
        struct { LONGLONG times[4]; ULONG attrs; } basic={0};
        basic.attrs=d.attrs&~(FILE_ATTRIBUTE_NORMAL|FILE_ATTRIBUTE_READONLY);
        if(!(mode&0222)) basic.attrs|=FILE_ATTRIBUTE_READONLY;
        if(!basic.attrs) basic.attrs=FILE_ATTRIBUTE_NORMAL;
        IO_STATUS_BLOCK io;
        NTSTATUS status=NtSetInformationFile(h,&io,&basic,sizeof basic,(FILE_INFORMATION_CLASS)4);
        if(status) rc=error(status);
    }
    return rc;
}

int fchmod(int fd,mode_t mode)
{
    HANDLE h=rt_file(fd);
    if(!h) return errno==ESPIPE?fail(ENOTSUP):-1;
    /* The restricted package process may have inherited handles outside /.
       Borrow exactly this handle and never reopen it by name with more rights. */
    if(prefix_only) return fail(EACCES);
    return change_mode(h,mode);
}

int chmod(const char *name,mode_t mode)
{
    HANDLE h;
    if(mutable_name(name) || acquire_mode(name,&h,FILE_WRITE_ATTRIBUTES,FILE_OPEN,0,0)) return -1;
    int rc=change_mode(h,mode);
    NtClose(h);
    return rc;
}

int fchmodat(int fd,const char *name,mode_t mode,int flags)
{
    if(flags&~AT_SYMLINK_NOFOLLOW) return fail(EINVAL);
    if(fd==AT_FDCWD || (name && name[0]=='/')) return chmod(name,mode);
    /* An inherited directory may point outside a restricted package prefix. */
    if(prefix_only) return fail(EACCES);
    HANDLE h;
    if(open_child(fd,name,&h,FILE_WRITE_ATTRIBUTES,0)) return -1;
    int rc=change_mode(h,mode);
    NtClose(h);
    return rc;
}

static int make_temp(char *pattern,int directory,int tail)
{
    FsWorkspace *fs=fs_workspace();
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
    if(!pattern) return fail(EINVAL);
    size_t n=0;
    while(pattern[n]) if(++n>=CAP) return fail(ENAMETOOLONG);
    if(tail<0 || n<6 || (size_t)tail>n-6) return fail(EINVAL);
    char *suffix=pattern+n-6-tail;
    for(int i=0;i<tail;i++)
        if(suffix[6+i]=='/' || suffix[6+i]=='\\') return fail(EINVAL);
    for(int i=0;i<6;i++) if(suffix[i]!='X') return fail(EINVAL);
    if(!rt_available()) return fail(EMFILE);
    union { TOKEN_USER u; BYTE b[256]; } user;
    union { ACL acl; BYTE b[256]; } acl;
    ULONG bytes;
    SECURITY_DESCRIPTOR sd;
    if(NtQueryInformationToken((HANDLE)(LONG_PTR)-4,TokenUser,&user,sizeof user,&bytes)!=0 ||
       RtlCreateSecurityDescriptor(&sd,SECURITY_DESCRIPTOR_REVISION)!=0 ||
       RtlCreateAcl(&acl.acl,sizeof acl,ACL_REVISION)!=0 ||
       RtlAddAccessAllowedAce(&acl.acl,ACL_REVISION,FILE_GENERIC_READ|FILE_GENERIC_WRITE|DELETE|(directory?FILE_TRAVERSE:0),user.u.User.Sid)!=0 ||
       RtlSetDaclSecurityDescriptor(&sd,TRUE,&acl.acl,FALSE)!=0) return fail(EACCES);
    sd.Control|=SE_DACL_PROTECTED;
    for(int retry=0;retry<64;retry++){
        BYTE random[6];
        if(getrandom(random,sizeof random,0)!=(ssize_t)sizeof random) return -1;
        for(int i=0;i<6;i++) suffix[i]=alphabet[random[i]&63];
        UNICODE_STRING u;
        if(resolve(pattern,&u)) return -1;
        OBJECT_ATTRIBUTES oa;
        InitializeObjectAttributes(&oa,&u,OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE,fs->rt_root,&sd);
        IO_STATUS_BLOCK io;
        HANDLE h;
        NTSTATUS s=NtCreateFile(&h,FILE_GENERIC_READ|FILE_GENERIC_WRITE,&oa,&io,NULL,
            FILE_ATTRIBUTE_NORMAL,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            FILE_CREATE,(directory?FILE_DIRECTORY_FILE:FILE_NON_DIRECTORY_FILE)|FILE_SYNCHRONOUS_IO_NONALERT,NULL,0);
        if(!s && directory){NtClose(h);return 0;}
        if(!s) return rt_attach(h,O_RDWR);
        if(s!=(NTSTATUS)0xc0000035) return error(s);
    }
    return fail(EEXIST);
}
int mkstemp(char *pattern){return make_temp(pattern,0,0);}
int mkstemps(char *pattern,int tail){return make_temp(pattern,0,tail);}
int rt_mkdtemp(char *pattern){return make_temp(pattern,1,0);}

/* Keep cleanup attached to the Windows file object across dup and process
   exit. No second pathname lookup, replacement race or shared data access. */
int rt_tmpfd(void)
{
    FsWorkspace *fs=fs_workspace();
    char name[]="/tmp/.nx-XXXXXXXXXXXXXXXX";
    /* Standalone SDK probes have a relative root and no absolute mounts. */
    const char *target=rt_mounts.count?name:name+1;
    static const char digits[]="0123456789abcdef";
    if(!rt_available()) return fail(EMFILE);
    for(int attempt=0;attempt<32;attempt++){
        BYTE random[8];
        if(getrandom(random,sizeof random,0)!=(ssize_t)sizeof random) return -1;
        char *next=name+sizeof "/tmp/.nx-"-1;
        for(size_t i=0;i<sizeof random;i++){
            *next++=digits[random[i]>>4];
            *next++=digits[random[i]&15];
        }
        UNICODE_STRING u;
        if(resolve(target,&u)) return -1;
        if(!u.Length) return fail(EACCES);
        OBJECT_ATTRIBUTES oa;
        InitializeObjectAttributes(&oa,&u,OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE,fs->rt_root,NULL);
        IO_STATUS_BLOCK io;
        HANDLE h;
        NTSTATUS status=NtCreateFile(&h,FILE_GENERIC_READ|FILE_GENERIC_WRITE|DELETE,&oa,&io,NULL,
            FILE_ATTRIBUTE_TEMPORARY,0,FILE_CREATE,
            FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT|FILE_DELETE_ON_CLOSE,NULL,0);
        if(!status) return rt_attach(h,O_RDWR|O_CLOEXEC);
        if(status!=(NTSTATUS)0xc0000035) return error(status);
    }
    return fail(EEXIST);
}
#endif
