#pragma once
#include "../internal.h"
#include "mount.h"

/* The cwd is process-wide. Resolving a path, probing executable headers and
   holding an image for exec must not use another thread's temporary state. */
typedef struct {
    char key[RT_PATH_UNITS];
    WCHAR units[RT_PATH_UNITS];
    ULONG bytes,count;
} Conversion;

typedef struct {
    WCHAR path[RT_PATH_UNITS],input[RT_PATH_UNITS],logical[RT_PATH_UNITS],root[RT_PATH_UNITS];
    WCHAR cwd[RT_PATH_UNITS];
    size_t rootlen,cwd_len;
    int cwd_anchor;
    int active;
    HANDLE rt_root;
    Conversion conversions[4];
    unsigned replacement,skip;
    struct { int state; unsigned serial; } volumes[NS_ANCHORS];
    struct {
        char cookie[10];
        WCHAR bom,target[RT_PATH_UNITS];
    } link_data;
    char target_text[RT_PATH_UNITS],expanded[RT_PATH_UNITS];
    HANDLE image_locks[67];
    int lock_count;
} FsWorkspace;

FsWorkspace *rt_thread_fs(void);
