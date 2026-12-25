"""Apply H to the private F runtime and Fish host."""
from pathlib import Path


def lx(text,src):
    here=Path(__file__).parent
    common=(here/'lx.inc').read_text()
    def swap(old,new):
        nonlocal text
        assert text.count(old)==1,old
        text=text.replace(old,new)
    def span(start,end,new):
        nonlocal text
        a=text.index(start)
        b=text.index(end,a)
        text=text[:a]+new+text[b:]

    span('typedef struct {\n    LONGLONG id,created','} FileStat;','')
    swap('} FileStat;',(here/'compat.inc').read_text()+common)
    # Move the F reader before FileStat, replacing its writer.
    a=text.index('/* E: never reuse',text.index('} Lookup;'))
    b=text.index('static int by_name(',a)
    text=text[:a]+(here/'lx-write.inc').read_text()+text[b:]
    span('    /* Avoid an extra query per entry','    IO_STATUS_BLOCK io;', '    (void)probe;\n')
    span('    if(!(d->attrs&FILE_ATTRIBUTE_DIRECTORY) && !ns_exe_suffix','    lookup->name=*u;','')
    swap('oa,&io,d,sizeof *d,(FILE_INFORMATION_CLASS)68);','oa,&io,d,sizeof *d,(FILE_INFORMATION_CLASS)70);')
    swap('if(s || (d->attrs&','if(s || io.Information!=sizeof *d || (d->attrs&')
    span('    IO_STATUS_BLOCK io;\n    NTSTATUS s=NtQueryInformationFile(h,&io,data,sizeof *data,(FILE_INFORMATION_CLASS)68);',
         '\n}', '''    if(lx_query(h,data)) return 0;
    /* Directory anchors and locked PE images lack FILE_READ_EA. */
    IO_STATUS_BLOCK io;
    *data=(FileStat){0};
    NTSTATUS s=NtQueryInformationFile(h,&io,data,72,(FILE_INFORMATION_CLASS)68);
    if(s) return error(s);
    if((data->attrs&FILE_ATTRIBUTE_DIRECTORY) || ns_handle_exe(h)) return 0;
    UNICODE_STRING empty={0};
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.RootDirectory=h,.ObjectName=&empty};
    HANDLE reader;
    s=NtOpenFile(&reader,FILE_READ_ATTRIBUTES|FILE_READ_EA|SYNCHRONIZE,&oa,&io,
                 7,FILE_SYNCHRONOUS_IO_NONALERT);
    if(s) return error(s);
    int ok=lx_query(reader,data);
    NtClose(reader);
    return ok?0:fail(EIO);''')
    span('    if(h && S_ISREG(st->st_mode) && !(st->st_mode&0100)', '    st->st_nlink=d.links;', '''    if(S_ISREG(st->st_mode) && !(st->st_mode&0100) && lx_valid(&d) &&
       !(d.attrs&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_REPARSE_POINT)))
        st->st_mode=S_IFREG|(d.mode&07777);
''')
    swap('int kind=ea_mode(h)>0?', 'int kind=lx_candidate(h)>0?')
    swap('ea_mode(h)!=1','lx_candidate(h)!=1')
    span('        int prior=ea_mode(h);','        if(status) rc=error(status);','''        int present=(d.flags&LX_HAS_MODE)!=0;
        if(present && !lx_valid(&d)){NtClose(h);return fail(EINVAL);}
        ULONG next=LX_REG|(mode&07777);
        int change=!present || d.mode!=next;
        if(change && lx_write(h,next,1)){NtClose(h);return -1;}
        NTSTATUS status=NtSetInformationFile(h,&io,&basic,sizeof basic,(FILE_INFORMATION_CLASS)4);
        if(status && change && lx_write(h,d.mode,present)){NtClose(h);return fail(EIO);}
''')
    native=text
    host=src/'win32-launch.c'
    text=host.read_text(encoding='utf8')
    swap('static int host_ea(HANDLE file){',common+'\nstatic int host_ea(HANDLE file){')
    swap('ReOpenFile(file,FILE_READ_EA,7,0)','ReOpenFile(file,FILE_READ_EA|FILE_READ_ATTRIBUTES,7,0)')
    swap('int bit=ea_mode(h);','int bit=lx_candidate(h);')
    span('    return mode|((!(attrs&','\n#include <time.h>', '''    FileStat d;
    if(!(attrs&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_SYSTEM)) &&
       !(mode&0100)){
        HANDLE reader=ReOpenFile(file,FILE_READ_ATTRIBUTES|FILE_READ_EA,7,0);
        if(reader!=INVALID_HANDLE_VALUE){
            if(lx_query(reader,&d) && lx_valid(&d)) mode=d.mode&07777;
            CloseHandle(reader);
        }
    }
    return mode;
}''')
    host.write_text(text,encoding='utf8',newline='\n')
    return native
