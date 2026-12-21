#pragma once
#include "nt-process.h"
NTSYSAPI NTSTATUS NTAPI NtQueryInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);
NTSYSAPI NTSTATUS NTAPI NtQuerySecurityObject(HANDLE,SECURITY_INFORMATION,PSECURITY_DESCRIPTOR,ULONG,PULONG);
NTSYSAPI NTSTATUS NTAPI RtlGetAce(PACL,ULONG,PVOID *);
NTSYSAPI BOOLEAN NTAPI RtlEqualSid(PSID,PSID);

NTSYSAPI NTSTATUS NTAPI NtQueryInformationToken(HANDLE,TOKEN_INFORMATION_CLASS,PVOID,ULONG,PULONG);

static unsigned ns_display_bits(DWORD mask)
{
    return (mask&(FILE_READ_DATA|GENERIC_READ|GENERIC_ALL)?4u:0u) |
           (mask&(FILE_WRITE_DATA|GENERIC_WRITE|GENERIC_ALL)?2u:0u) |
           (mask&(FILE_EXECUTE|GENERIC_EXECUTE|GENERIC_ALL)?1u:0u);
}

static int ns_exe_suffix(HANDLE file)
{
    struct { ULONG length; WCHAR name[4096]; } info;
    IO_STATUS_BLOCK io;
    if(NtQueryInformationFile(file,&io,&info,sizeof info,(FILE_INFORMATION_CLASS)9)!=0 ||
       info.length<8 || info.length>sizeof info.name || (info.length&1)) return 0;
    WCHAR *p=info.name+info.length/2-4;
    return p[0]=='.' && (p[1]|32)=='e' && (p[2]|32)=='x' && (p[3]|32)=='e';
}

static unsigned ns_file_mode(HANDLE file,DWORD attrs)
{
    union { SECURITY_DESCRIPTOR_RELATIVE sd; BYTE bytes[8192]; } buf;
    ULONG len=0;
    unsigned allow=0,deny=0;
    if(NtQuerySecurityObject(file,OWNER_SECURITY_INFORMATION|GROUP_SECURITY_INFORMATION|
            DACL_SECURITY_INFORMATION,(PSECURITY_DESCRIPTOR)&buf,sizeof buf,&len)!=0 ||
            len<sizeof buf.sd || len>sizeof buf || !(buf.sd.Control&SE_SELF_RELATIVE)) return 0;
    if(!buf.sd.Dacl || !(buf.sd.Control&SE_DACL_PRESENT)) allow=0777;
    else{
        if(buf.sd.Dacl>len-sizeof(ACL) || buf.sd.Owner>=len || buf.sd.Group>=len) return 0;
        PACL acl=(PACL)(buf.bytes+buf.sd.Dacl);
        if(acl->AclSize>len-buf.sd.Dacl) return 0;
        union { TOKEN_USER u; BYTE b[256]; } user;
        union { TOKEN_GROUPS g; BYTE b[8192]; } groups;
        HANDLE token=(HANDLE)(LONG_PTR)-4;
        ULONG size;
        int member=buf.sd.Owner && NtQueryInformationToken(token,TokenUser,&user,sizeof user,&size)==0 &&
            RtlEqualSid(user.u.User.Sid,buf.bytes+buf.sd.Owner) &&
            NtQueryInformationToken(token,TokenGroups,&groups,sizeof groups,&size)==0;
        SID world={SID_REVISION,1,SECURITY_WORLD_SID_AUTHORITY,{SECURITY_WORLD_RID}};
        for(ULONG i=0;i<acl->AceCount;i++){
            void *entry;
            if(RtlGetAce(acl,i,&entry)!=0) return 0;
            ACCESS_ALLOWED_ACE *ace=entry;
            if(ace->Header.AceFlags&INHERIT_ONLY_ACE) continue;
            if(ace->Header.AceType!=ACCESS_ALLOWED_ACE_TYPE && ace->Header.AceType!=ACCESS_DENIED_ACE_TYPE) continue;
            PSID sid=&ace->SidStart;
            unsigned bits=ns_display_bits(ace->Mask),v=0;
            if(RtlEqualSid(sid,&world)) v=bits*0111;
            if(buf.sd.Owner && RtlEqualSid(sid,buf.bytes+buf.sd.Owner)) v|=bits<<6;
            if(buf.sd.Group && RtlEqualSid(sid,buf.bytes+buf.sd.Group)) v|=bits<<3;
            if(member){
                DWORD flags=SE_GROUP_ENABLED;
                if(ace->Header.AceType==ACCESS_DENIED_ACE_TYPE) flags|=SE_GROUP_USE_FOR_DENY_ONLY;
                for(ULONG j=0;j<groups.g.GroupCount;j++){
                    SID_AND_ATTRIBUTES *g=&groups.g.Groups[j];
                    if((g->Attributes&flags) && RtlEqualSid(sid,g->Sid)){v|=bits<<6;break;}
                }
            }
            if(ace->Header.AceType==ACCESS_DENIED_ACE_TYPE) deny|=v&~allow;
            else allow|=v&~deny;
        }
    }
    if(!(attrs&FILE_ATTRIBUTE_DIRECTORY)){
        if(attrs&FILE_ATTRIBUTE_READONLY) allow&=~0222u;
        if((allow&0111) && !(attrs&FILE_ATTRIBUTE_REPARSE_POINT) && !ns_exe_suffix(file)) allow&=~0111u;
    }
    return allow;
}
