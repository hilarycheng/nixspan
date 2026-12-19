#pragma once

struct utsname {
    char sysname[64],nodename[256],release[64],version[64],machine[64];
};
int uname(struct utsname *);
