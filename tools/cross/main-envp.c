/* Optional bridge for programs that use the historical three-argument main.
   Compile the program's entry unit with -Dmain=nx_main_envp. */
#include <stdlib.h>
#include <unistd.h>

int nx_main_envp(int,char **,char **);

int main(int argc,char **argv)
{
    return nx_main_envp(argc,argv,environ);
}
