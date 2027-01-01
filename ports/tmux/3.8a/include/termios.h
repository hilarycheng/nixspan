#pragma once
#include_next <termios.h>
/* Additional mode bits used by the pane backend. */
#define OCRNL 8u
#define ONLRET 0x20u
#define ECHOCTL 0x200u
#define ECHOKE 0x800u
#define ECHOPRT 0x400u
