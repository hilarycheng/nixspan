#pragma once
#include_next <pwd.h>
void setpwent(void);
void endpwent(void);
struct passwd *getpwent(void);
