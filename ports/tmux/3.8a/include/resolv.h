#pragma once
#include <stddef.h>
int b64_pton(const char *,unsigned char *,size_t);
int b64_ntop(const unsigned char *,size_t,char *,size_t);
