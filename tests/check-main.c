#include <signal.h>
int api_test(void);

int main(void)
{
#ifdef SIGPIPE
    if(signal(SIGPIPE,SIG_IGN)==SIG_ERR) return 101;
#endif
    return api_test();
}
