void nx_path(const void *,long,unsigned,unsigned,unsigned,const char *,unsigned);
#define NX_PATH(id,fn,oa,access,how,options,...) __extension__ ({ \
    NX_SPAN(id); \
    long nx_status=fn(__VA_ARGS__); \
    nx_path(oa,nx_status,access,how,options,__func__,__LINE__); \
    nx_status; })
#define NX_PATH_NtOpenFile(id,h,a,oa,io,share,opts) \
    NX_PATH(id,NtOpenFile,oa,a,1,opts,h,a,oa,io,share,opts)
#define NX_PATH_NtCreateFile(id,h,a,oa,io,sz,attr,share,how,opts,ea,len) \
    NX_PATH(id,NtCreateFile,oa,a,how,opts,h,a,oa,io,sz,attr,share,how,opts,ea,len)
#define NX_PATH_NtQueryInformationByName(id,oa,io,data,size,cls) \
    NX_PATH(id,NtQueryInformationByName,oa,0,0,cls,oa,io,data,size,cls)
