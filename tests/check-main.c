#include <signal.h>
int api_test(void);

int main(int argc,char **argv)
{
    (void)argc;
    (void)argv;
#ifdef SIGPIPE
    if(signal(SIGPIPE,SIG_IGN)==SIG_ERR) return 101;
#endif
    return api_test();
}
