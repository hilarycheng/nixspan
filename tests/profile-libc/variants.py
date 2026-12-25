"""Apply experimental changes only to the private benchmark copy of fs.c."""
def variant(text, mode):
    if mode=='A':
        return text
    if mode=='B':
        old='    return NtReadFile(h,NULL,NULL,NULL,&io,head,sizeof head,NULL,NULL)==0'
        assert text.count(old)==1
        return text.replace(old,'''    LARGE_INTEGER zero={0};
    if(NtReadFile(h,NULL,NULL,NULL,&io,head,3,&zero,NULL)!=0 ||
       io.Information<3 || head[0]!='#' || head[1]!='!') return 0;
    return NtReadFile(h,NULL,NULL,NULL,&io,head,sizeof head,&zero,NULL)==0''')
    assert mode in ('C','D','D0')
    # Remove both header reads and the request for read/execute access.
    # Keep rt_script_kind for actual execution. This is NOT POSIX-compatible stat.
    a=text.index('        if(lookup && rt_mounts.count')
    b=text.index('#endif',a)
    text=text[:a]+text[b:]
    a=text.index('    if(!S_ISREG',text.index('static void script_mode('))
    b=text.index('\n}',a)
    text=text[:a]+'    (void)name; (void)st; (void)h; (void)lookup;'+text[b:]
    return text if mode=='C' else ea_variant(text,mode=='D')


def ea_variant(text, scan):
    from pathlib import Path
    def swap(old,new):
        nonlocal text
        assert text.count(old)==1, old
        text=text.replace(old,new)
    start=text.index('API NtQueryDirectoryFile(')
    end=text.index('struct rt_dir {',start)
    defs=text[start:end]
    text=text[:start]+text[end:]
    extra=Path(__file__).with_name('ea.inc').read_text()
    swap('static int by_name(',defs+extra+'\nstatic int by_name(')
    swap('    lookup->name=*u;', '''    if(!(d->attrs&FILE_ATTRIBUTE_DIRECTORY) && !ns_exe_suffix(u->Buffer,u->Length/2) &&
       (!SCAN_ENABLED || !ea_absent(oa,d))) return 0;
    lookup->name=*u;'''.replace('SCAN_ENABLED',str(int(scan))))
    swap('if(lookup && !(options&FILE_DIRECTORY_FILE)){','if(lookup) rights|=FILE_READ_EA;\n        if(lookup && !(options&FILE_DIRECTORY_FILE)){')
    swap('acquire_child(parent,&lookup.name,&h,0,','acquire_child(parent,&lookup.name,&h,FILE_READ_EA,')
    swap('ULONG rights=FILE_READ_ATTRIBUTES|(acc==','ULONG rights=FILE_READ_ATTRIBUTES|FILE_READ_EA|(acc==')
    swap('    st->st_nlink=d.links;', '''    if(h && S_ISREG(st->st_mode) && !(st->st_mode&0100) &&
       !(d.attrs&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_REPARSE_POINT))){
        int x=ea_mode(h);
        if(x<0) return -1;
        if(x) st->st_mode|=0100;
    }
    st->st_nlink=d.links;''')
    swap('if(mode&X_OK) rights|=FILE_EXECUTE;', 'if(mode&X_OK) rights|=FILE_EXECUTE|FILE_READ_EA;')
    swap('!ns_handle_exe(h) && !rt_script_kind(name)','!ns_handle_exe(h) && ea_mode(h)!=1')
    swap('acquire_mode(name,&h,FILE_WRITE_ATTRIBUTES,FILE_OPEN,0,0)', 'acquire_mode(name,&h,FILE_WRITE_ATTRIBUTES|FILE_WRITE_EA|FILE_READ_EA,FILE_OPEN,0,0)')
    swap('        NTSTATUS status=NtSetInformationFile(h,&io,&basic,sizeof basic,(FILE_INFORMATION_CLASS)4);', '''        hints.count=0;
        int prior=ea_mode(h),bit=(mode&0100)!=0;
        if(prior<0 || (prior!=bit && ea_write(h,bit))){NtClose(h);return -1;}
        NTSTATUS status=NtSetInformationFile(h,&io,&basic,sizeof basic,(FILE_INFORMATION_CLASS)4);
        if(status && prior!=bit) ea_write(h,prior);''')
    return text
