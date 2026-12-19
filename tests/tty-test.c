#include <errno.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)

static int raw_test(const char *action)
{
    struct termios saved,raw,current;
    CHECK(!tcgetattr(0,&saved));
    CHECK(saved.c_lflag==(ICANON|ECHO) && saved.c_iflag==ICRNL);
    raw=saved;
    raw.c_lflag&=~(ICANON|ECHO|IEXTEN);
    raw.c_iflag&=~(ICRNL|INLCR);
    raw.c_cc[VMIN]=1;
    raw.c_cc[VTIME]=1;
    CHECK(tcsetattr(0,TCSANOW,&raw)==-1 && errno==EINVAL);
    raw.c_cc[VTIME]=0;
    CHECK(tcsetattr(0,TCSAFLUSH,&raw)==-1 && errno==EINVAL);
    CHECK(!tcgetattr(0,&current) && !memcmp(&current,&saved,sizeof saved));
    CHECK(!tcsetattr(0,TCSANOW,&raw));
    if(!strcmp(action,"abandon")) _exit(17);
    CHECK(!tcgetattr(1,&current) && !memcmp(&current,&raw,sizeof raw));
    CHECK(write(1,"raw> ",5)==5);
    for(int i=0;i<32;i++){
        unsigned char c;
        CHECK(read(0,&c,1)==1);
        const char *digits="0123456789abcdef";
        char out[]={digits[c>>4],digits[c&15],' '};
        CHECK(write(1,out,sizeof out)==sizeof out);
        if(c==13) break;
    }
    CHECK(!tcsetattr(0,TCSADRAIN,&saved));
    CHECK(!tcgetattr(0,&current) && !memcmp(&current,&saved,sizeof saved));
    CHECK(write(1,"\n",1)==1);
    return 0;
}

int main(int argc,char **argv)
{
    if(argc!=2) return 2;
    if(!strcmp(argv[1],"pipe")){
        struct termios t={0};
        CHECK(tcgetattr(0,&t)==-1 && errno==ENOTTY);
        CHECK(tcsetattr(0,TCSANOW,&t)==-1 && errno==ENOTTY);
        CHECK(tcgetattr(-1,&t)==-1 && errno==EBADF);
        return 0;
    }
    if(!strcmp(argv[1],"raw") || !strcmp(argv[1],"abandon")) return raw_test(argv[1]);
    return 2;
}
