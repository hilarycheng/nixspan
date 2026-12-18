#include <unistd.h>
#include <sys/wait.h>

int main(int argc,char **argv)
{
    (void)argc;
    (void)argv;
    pid_t pid = fork();
    if (pid < 0)
        return 1;
    if (pid == 0)
        _exit(42);

    int status;
    if (waitpid(pid, &status, 0) != pid)
        return 1;

    return WIFEXITED(status) && WEXITSTATUS(status) == 42 ? 0 : 1;
}
