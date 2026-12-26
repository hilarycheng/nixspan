#pragma once
#include_next <fcntl.h>
/* An open never assigns a controlling terminal in Nixspan. */
#define O_NOCTTY 0
