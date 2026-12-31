#pragma once
#include_next <sys/socket.h>
/* OpenSSH parses the control tag in monitor_fdpass. The TCP bridge still
   rejects descriptor passing, so this tag stays private to this port. */
#define SCM_RIGHTS 1
