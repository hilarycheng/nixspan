#pragma once
#include_next <grp.h>
void setgrent(void);
void endgrent(void);
struct group *getgrent(void);
int initgroups(const char *,gid_t);
