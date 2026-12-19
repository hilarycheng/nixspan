#pragma once
#include <sys/types.h>
struct passwd { uid_t pw_uid; };
struct passwd *getpwnam(const char *);
struct passwd *getpwuid(uid_t);
