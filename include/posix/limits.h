#pragma once
#define MB_LEN_MAX 4
#include_next <limits.h>
#include <sys/pipe.h>
#define PATH_MAX 4096
#define NAME_MAX 255
#define PIPE_BUF NX_PIPE_ATOMIC
#define LINE_MAX 2048
#define SSIZE_MAX __PTRDIFF_MAX__
