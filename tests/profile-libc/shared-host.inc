/* Fish keeps one reference across commands. Native clients own their views. */
static HANDLE ea_owner;
static void ea_close(void)
{
    CloseHandle(ea_owner);
}
static BOOL CALLBACK ea_start(PINIT_ONCE once,PVOID param,PVOID *ctx)
{
    (void)once; (void)param; (void)ctx;
    ea_owner=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,4096,
                                L"Local\\nixspan-bench-ea-g1");
    if(ea_owner && atexit(ea_close)) ea_close();
    return TRUE;
}
