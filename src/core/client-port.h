#pragma once
#include <windows.h>

/* A local, per-shell rendezvous. The address confers no launch rights.
   The host obtains the peer's identity from the pipe, never the request. */
/* The pipe name is enumerable. Keep the host proof out of that name. */
typedef struct { BYTE nonce[16],proof[16]; } ClientKey;
enum { CLIENT_NUL=32, CLIENT_UNITS=32767, CLIENT_PATH=260 };
typedef struct {
    ULONG kind[3];
    HANDLE streams[3];
    WCHAR cwd[CLIENT_PATH];
    WCHAR line[CLIENT_UNITS];
    WCHAR image[CLIENT_PATH],environment[CLIENT_UNITS];
} ClientRequest;

static inline void client_suffix(WCHAR *dst,const ClientKey *key)
{
    static const WCHAR hex[]=L"0123456789abcdef";
    for(unsigned i=0;i<sizeof key->nonce;i++){
        dst[2*i]=hex[key->nonce[i]>>4];
        dst[2*i+1]=hex[key->nonce[i]&15];
    }
    dst[2*sizeof key->nonce]=0;
}

static inline int client_enabled(const ClientKey *key)
{
    unsigned nonce=0,proof=0;
    for(unsigned i=0;i<sizeof key->nonce;i++) nonce|=key->nonce[i];
    for(unsigned i=0;i<sizeof key->proof;i++) proof|=key->proof[i];
    return nonce && proof;
}

/* Use the same fixed names for Native handoff and kernel image checks. */
static const struct { const char *command; const WCHAR *leaf; } client_names[]={
    {"/bin/nc",L"nc"},{"/bin/telnet",L"telnet"},{"/bin/curl",L"curl"},
    {"/bin/diff",L"diff"},{"/bin/patch",L"patch"},{"/bin/less",L"less"},
    {"/bin/rg",L"rg"},{"/bin/wget",L"wget"},
    {"/bin/fd",L"fd"},{"/bin/fzf",L"fzf"},{"/bin/vim",L"vim"},
    {"/bin/7z",L"7z"},{"/bin/dos2unix",L"dos2unix"},{"/bin/unix2dos",L"unix2dos"},
    {"/bin/ping",L"ping"},{"/bin/tar",L"tar"},{"/bin/zip",L"zip"},
    {"/bin/unzip",L"unzip"},{"/bin/xz",L"xz"},{"/bin/gzip",L"gzip"},
    {"/bin/gunzip",L"gunzip"},{"/bin/htop",L"htop"},{"/bin/awk",L"awk"},
    {"/bin/xzdec",L"xzdec"},{"/bin/lzmadec",L"lzmadec"},{"/bin/lzmainfo",L"lzmainfo"},
    {"/bin/brotli",L"brotli"},{"/bin/zstd",L"zstd"},{"/bin/unzstd",L"unzstd"},
    {"/bin/zstdcat",L"zstdcat"},{"/bin/unxz",L"unxz"},{"/bin/xzcat",L"xzcat"},
    {"/bin/nvim",L"nvim"},
    {"/bin/groff",L"groff"},{"/bin/troff",L"troff"},{"/bin/grotty",L"grotty"},
    {"/bin/tbl",L"tbl"},{"/bin/preconv",L"preconv"},{"/bin/eqn",L"eqn"},{"/bin/pic",L"pic"},
    {"/bin/soelim",L"soelim"}
};

static inline int client_command(const char *name)
{
    for(unsigned i=0;i<ARRAYSIZE(client_names);i++){
        const char *a=client_names[i].command,*b=name;
        while(*a && *a==*b){a++;b++;}
        if(!*a && (!*b || (b[0]=='.' && b[1]=='e' && b[2]=='x' && b[3]=='e' && !b[4]))) return 1;
    }
    return 0;
}

#ifdef NATIVE
int rt_client_streams(ClientKey *,ClientRequest *);
int rt_console_streams(ClientKey *,ClientRequest *);
#endif
