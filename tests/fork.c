#include <unistd.h>
#include <sys/wait.h>

int main(void)
{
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
