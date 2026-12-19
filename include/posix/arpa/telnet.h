#pragma once

/* RFC 854 command bytes and the option numbers used by terminal clients. */
#define SE   240
#define SB   250
#define WILL 251
#define WONT 252
#define DO   253
#define DONT 254
#define IAC  255

#define TELOPT_ECHO          1
#define TELOPT_SGA           3
#define TELOPT_TTYPE        24
#define TELOPT_NAWS         31
#define TELOPT_NEW_ENVIRON  39
#define TELQUAL_IS           0
#define TELQUAL_SEND         1
