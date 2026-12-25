"""Build E from the original libc, leaving the D baseline unchanged."""
from pathlib import Path

def compat(text,src,lazy=False):
    here=Path(__file__).parent
    common=(here/'compat.inc').read_text()
    native=(here/'compat-native.inc').read_text()
    if lazy:
        native=native[:native.index('/* Never move')]
    def swap(old,new):
        nonlocal text
        assert text.count(old)==1,old
        text=text.replace(old,new)
    swap('static int by_name(',common+native+'\nstatic int by_name(')
    swap('if(probe && !(d->attrs&FILE_ATTRIBUTE_DIRECTORY) && d->size>=3)',
         'if(!(d->attrs&FILE_ATTRIBUTE_DIRECTORY) && !ns_exe_suffix(u->Buffer,u->Length/2))')
    swap('if(lookup && !(options&FILE_DIRECTORY_FILE)){','if(lookup) rights|=FILE_READ_EA;\n        if(lookup && !(options&FILE_DIRECTORY_FILE)){')
    swap('acquire_child(parent,&lookup.name,&h,0,','acquire_child(parent,&lookup.name,&h,FILE_READ_EA,')
    swap('ULONG rights=FILE_READ_ATTRIBUTES|(acc==','ULONG rights=FILE_READ_ATTRIBUTES|FILE_READ_EA|(acc==')
    swap('    st->st_nlink=d.links;', '''    if(h && S_ISREG(st->st_mode) && !(st->st_mode&0100) &&
       !(d.attrs&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_REPARSE_POINT))){
        int x=compatible_mode(h,lookup && lookup->anchor>=0 && lookup->probe,d.size);
        if(x<0) return fail(EIO);
        if(x) st->st_mode|=0100;
    }
    st->st_nlink=d.links;''')
    swap('if(mode&X_OK) rights|=FILE_EXECUTE;', 'if(mode&X_OK) rights|=FILE_EXECUTE|FILE_READ_EA;')
    swap('!ns_handle_exe(h) && !rt_script_kind(name)','!ns_handle_exe(h) && compatible_mode(h,0,3)!=1')
    swap('if(acquire(name,&h,FILE_READ_ATTRIBUTES|FILE_READ_DATA|FILE_EXECUTE,FILE_OPEN,FILE_NON_DIRECTORY_FILE))',
         'if(acquire(name,&h,FILE_READ_ATTRIBUTES|FILE_READ_EA|FILE_READ_DATA|FILE_EXECUTE,FILE_OPEN,FILE_NON_DIRECTORY_FILE))')
    swap('int kind=script_header(h);','int kind=ea_mode(h)>0?script_header(h):0;')
    a=text.index('static void script_mode(')
    b=text.index('#endif',a)
    text=text[:a]+text[b:]
    swap('    if(!rc) script_mode(name,st,h,&lookup);','')
    swap('    if(!rc && fd==AT_FDCWD) script_mode(name,st,h,&lookup);','')
    swap('acquire_mode(name,&h,FILE_WRITE_ATTRIBUTES,FILE_OPEN,0,0)', 'acquire_mode(name,&h,FILE_WRITE_ATTRIBUTES|FILE_WRITE_EA|FILE_READ_EA,FILE_OPEN,0,0)')
    swap('        NTSTATUS status=NtSetInformationFile(h,&io,&basic,sizeof basic,(FILE_INFORMATION_CLASS)4);', '''        int prior=ea_mode(h);
        if(prior<0){NtClose(h);return fail(EIO);}
        int bit=(mode&0100)?1:(legacy_header(h,0)==0?EA_ABSENT:0);
        if(prior!=bit && ea_write(h,bit)){NtClose(h);return -1;}
        NTSTATUS status=NtSetInformationFile(h,&io,&basic,sizeof basic,(FILE_INFORMATION_CLASS)4);
        if(status && prior!=bit) ea_write(h,prior);''')
    if lazy:
        swap('int x=compatible_mode(h,lookup && lookup->anchor>=0 && lookup->probe,d.size);','int x=ea_mode(h);')
        swap('if(x) st->st_mode|=0100;', 'if(x==1) st->st_mode|=0100;')
        swap('compatible_mode(h,0,3)!=1','ea_mode(h)!=1')
        # An absent EA permits legacy exec. A chmod -x must leave a denial.
        swap('int bit=(mode&0100)?1:(legacy_header(h,0)==0?EA_ABSENT:0);',
             'int bit=(mode&0100)!=0;')
        a=text.index('        /* A mounted stat may need')
        b=text.index('        if(lookup) rights|=FILE_READ_EA;',a)
        text=text[:a]+'        ULONG probe=0;\n'+text[b:]
    host=src/'win32-launch.c'
    s=host.read_text(encoding='utf8')
    common=common.split('API NtSetEaFile')[0].replace('API NtQuery','NTSYSAPI NTSTATUS NTAPI NtQuery')+'static int ea_mode'+common.split('static int ea_mode')[1]
    s=s.replace('int ns_script_kind(HANDLE file)',common+'''
static int host_ea(HANDLE file){
    HANDLE h=ReOpenFile(file,FILE_READ_EA,7,0);
    if(h==INVALID_HANDLE_VALUE) return -1;
    int bit=ea_mode(h);
    CloseHandle(h);
    return bit;
}
int ns_script_kind(HANDLE file)''')
    s=s.replace('return ns_shebang(head,n);','return host_ea(file)>0?ns_shebang(head,n):0;')
    if lazy:
        s=s.replace('int ns_script_kind(HANDLE file)\n{','''int ns_candidate(HANDLE file){return host_ea(file)>0;}
int ns_script_kind(HANDLE file)
{
    if(!ns_candidate(file)) return 0;''')
        s=s.replace('return host_ea(file)>0?ns_shebang(head,n):0;', 'return ns_shebang(head,n);')
    s=s.replace('return ns_file_mode(file,attrs,NULL);','''unsigned mode=ns_file_mode(file,attrs,NULL);
    return mode|((!(attrs&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) && host_ea(file)==1)?0100:0);''')
    host.write_text(s,encoding='utf8',newline='\n')
    return text

def shared(text,src):
    here=Path(__file__).parent
    def patch(file,old,new):
        path=src/file
        s=path.read_text(encoding='utf8')
        assert s.count(old)==1
        path.write_text(s.replace(old,new),encoding='utf8',newline='\n')
    marker='Launch *ns_prepare('
    patch('win32-launch.c',marker,(here/'shared-host.inc').read_text()+marker)
    marker='    BOOL bash=session.count'
    patch('win32-launch.c',marker,'''    static INIT_ONCE init=INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&init,ea_start,NULL,NULL);
'''+marker)
    patch('runtime.c','    RtlExitUserProcess(rc&255);','''    extern void rt_ea_release(void);
    rt_ea_release();
    RtlExitUserProcess(rc&255);''')
    marker='static int ea_write('
    assert text.count(marker)==text.count('int x=ea_mode(h);')==1
    text=text.replace(marker,(here/'shared.inc').read_text()+marker)
    text=text.replace('int x=ea_mode(h);','int x=ea_cached(h,st->st_dev,&d);')
    marker='    return s?error(s):0;'
    a=text.index(marker,text.index('static int ea_write('))
    return text[:a]+'''    if(!s && ea_attach()) __atomic_fetch_add(&ea_page->epoch,1,__ATOMIC_RELEASE);
'''+text[a:]
