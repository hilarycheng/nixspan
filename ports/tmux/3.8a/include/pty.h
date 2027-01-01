#pragma once
#include <sys/types.h>
struct termios;
struct winsize;
/* The pane backend owns the pseudo-terminal and its child process. */
pid_t forkpty(int *,char *,struct termios *,struct winsize *);
