#pragma once
#include <sys/types.h>
struct group { gid_t gr_gid; };
struct group *getgrnam(const char *);
struct group *getgrgid(gid_t);
