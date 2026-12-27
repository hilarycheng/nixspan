#pragma once
#include_next <sys/socket.h>

/* Only stream.c interprets this tag for the private tmux terminal. */
#define SCM_RIGHTS 1
