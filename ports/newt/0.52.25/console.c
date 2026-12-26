#include <slang.h>

/* The console has no serial XON/XOFF. Preserve the foreground Ctrl+C
   setting when newt passes NUL instead of an explicit interrupt key. */
int nx_newt_init_tty(int key, int flow, int post)
{
    (void)flow;
    return SLang_init_tty(key ? key : -1, 1, post);
}

#include <newt.h>
#include "newt_pr.h"

/* newtGetKey retries an interrupted read. A Python signal handler cannot
   run until the form returns. Check the first byte after select and let
   newt decode the complete sequence, including its own Escape timeout. */
int nx_newt_form_key(void)
{
    unsigned int key=SLang_getkey();
    if(key==SLANG_GETKEY_ERROR || key>255 || SLang_ungetkey((unsigned char)key)<0)
        return NEWT_KEY_ERROR;
    return newtGetKey();
}
