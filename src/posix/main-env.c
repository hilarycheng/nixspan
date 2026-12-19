/* Opt-in adapter for packages whose main() takes the Unix envp argument.
   Compile only the package's entry object with -Dmain=nx_main_envp. */
#include <unistd.h>
int nx_main_envp(int,char **,char **);
int main(int argc,char **argv){return nx_main_envp(argc,argv,environ);}
