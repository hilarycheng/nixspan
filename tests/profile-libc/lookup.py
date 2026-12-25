"""I: remove redundant work within a single H metadata lookup."""
def lookup(text):
    def swap(a,b):
        nonlocal text
        assert text.count(a)==1,a
        text=text.replace(a,b)

    # A missing ancestor can still be a Nixspan link. Reuse the existing
    # resolver and depth budget, without a second failed open of the leaf.
    swap('static int by_name(', 'enum { LOOKUP_PREFIX=2 };\nstatic int by_name(')
    swap('    if(s || io.Information!=sizeof *d || (d->attrs&', '''    if((ULONG)s==0xc000003a) return LOOKUP_PREFIX;
    if(s || io.Information!=sizeof *d || (d->attrs&''')
    swap('            if(fast<0) return -1;', '''            if(fast==LOOKUP_PREFIX){
                int retry=follow_prefix(&u);
                if(retry<0) return -1;
                if(retry) continue;
                return fail(ENOENT);
            }
            if(fast<0) return -1;''')

    # Only stat has already tried the original path. For it, try the
    # suffixed candidate first. Recheck the unsuffixed name on a hit to
    # preserve shadowing even when another process just created that file.
    marker='/* Only the mounted SDK has a supervising Windows console host. */'
    swap(marker,'''static int missing_exact(OBJECT_ATTRIBUTES *oa)
{
    HANDLE exact;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtOpenFile(&exact,FILE_READ_ATTRIBUTES,oa,&io,
                          FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0);
    if(!s) NtClose(exact);
    return (ULONG)s==0xc0000034;
}

'''+marker)
    swap('''    if(!ns_exe_suffix(target,(ULONG)n)){
        if(n+4>=ARRAYSIZE(target)) return 0;
        NTSTATUS status=NtOpenFile(&h,FILE_READ_ATTRIBUTES,&oa,&io,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0);
        if(!status){NtClose(h);return 0;}
        if((ULONG)status!=0xc0000034) return 0;''','''    int append=!ns_exe_suffix(target,(ULONG)n);
    if(append){
        if(n+4>=ARRAYSIZE(target) || (!st && !missing_exact(&oa))) return 0;''')
    swap('    int ok=!check_image(h,IMAGE_SUBSYSTEM_WINDOWS_CUI);','''    if(append && st){
        u.Length-=8;
        if(!missing_exact(&oa)){NtClose(h);return 0;}
    }
    int ok=!check_image(h,IMAGE_SUBSYSTEM_WINDOWS_CUI);''')
    return text


def probe_missing(text):
    """J uses by-name results only for missing objects, never to grant access."""
    marker='static int follow_prefix(UNICODE_STRING *u)'
    assert text.count(marker)==1
    text=text.replace(marker,'''/* No handle or metadata survives a probe. Treat any uncertain result as
   a request for the original open, including access and reparse failures. */
static ULONG absent_status(OBJECT_ATTRIBUTES *oa)
{
    IO_STATUS_BLOCK io;
    LONGLONG data[12];
    NTSTATUS s=NtQueryInformationByName(oa,&io,data,sizeof data,(FILE_INFORMATION_CLASS)70);
    return (ULONG)s==0xc0000034 || (ULONG)s==0xc000003a?(ULONG)s:0;
}

'''+marker)
    marker='        NTSTATUS s=NtOpenFile(&h,FILE_READ_ATTRIBUTES,&oa,&io,7,0);'
    assert text.count(marker)==1
    text=text.replace(marker,'''        ULONG absent=absent_status(&oa);
        if(absent==0xc000003a) continue;
        if(absent) return fail(ENOENT);
'''+marker)
    marker='    if(NtOpenFile(&h,FILE_READ_ATTRIBUTES|FILE_READ_DATA|FILE_EXECUTE|SYNCHRONIZE,&oa,&io,'
    assert text.count(marker)==1
    return text.replace(marker,'''    if(st && append && absent_status(&oa)) return 0;
'''+marker)
