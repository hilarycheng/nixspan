#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>

int main(int argc,char **argv)
{
    char path[512],in,extra,mark;
    if(argc==1 && !strcmp(argv[0],"empty"))
        return getenv("TOKEN") || fcntl(0,F_GETFD)!=-1 || fcntl(31,F_GETFD)!=-1 ? 11:0;
    if(argc!=5 || argv[5] || strcmp(argv[0],"custom name") || argv[1][0] ||
       strcmp(argv[2],"\u9999\u6e2f \"\\") || !getenv("TOKEN") || strcmp(getenv("TOKEN"),argv[3]) ||
       getenv("UNRELATED") || !getenv("EMPTY") || *getenv("EMPTY")) return 12;
    if(!getcwd(path,sizeof path) || strcmp(path,argv[4])) return 13;
    int f=open("marker",O_RDONLY);
    if(f<0 || read(f,&mark,1)!=1 || close(f) || mark!=argv[3][0]) return 14;
    if(read(0,&in,1)!=1 || in!=mark || read(31,&extra,1)!=1 || extra!='x') return 15;
    if(read(8,&in,1)!=1 || in!=mark || fcntl(8,F_GETFD)!=0) return 18;
    for(int i=3;i<31;i++) if(i!=8 && fcntl(i,F_GETFD)!=-1) return 16;
    if(fcntl(31,F_GETFD)!=0 || write(1,&in,1)!=1 || write(2,&extra,1)!=1) return 17;
    return 0;
}
