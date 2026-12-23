#pragma once
/* Keep the legacy Git daemon only for isolated comparisons. */
#include <stdint.h>

enum { NX_STATUS=0x5358474e, NX_VERSION=2, NX_SNAPSHOT=1, NX_FULL=3, NX_LIMIT=512 };
typedef struct {
    uint32_t magic,version,op,sequence;
} Request;

typedef struct {
    int32_t staged,stashed,ahead,behind;
    char branch[128],tag[128],root[512],gitdir[8],prefix[8];
} Status;

typedef struct {
    Request header;
    Status status;
    uint64_t live;
    int32_t show_dirty,dirty;
    char default_branch[128];
} Response;

_Static_assert(sizeof(Request)==16 && sizeof(Response)==960,"session protocol");
static inline int safe_text(const char *s,size_t size,int path)
{
    for(size_t i=0;i<size;i++){
        unsigned char c=(unsigned char)s[i];
        if(!c) return 1;
        if(c<32 || c==127 || (!path && c>=128)) return 0;
    }
    return 0;
}
