#pragma once
#include_next <unistd.h>
/* Only the tmux service backend implements this operation. */
int daemon(int,int);
