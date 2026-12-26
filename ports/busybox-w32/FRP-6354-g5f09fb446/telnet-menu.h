/* Nixspan's console binding for the Telnet applet only. The escape menu
   uses a single-byte read. Data and option negotiation use safe_read. */
#include "libbb.h"
#include <io.h>

static void doexit(int) NORETURN;

static ssize_t nx_menu_read(int fd,void *dst,size_t count,int peer)
{
    if(fd!=STDIN_FILENO || count!=1 || !isatty(fd))
        return winansi_read(fd,dst,count);
    for(;;){
        full_write1_str("telnet> ");
        ssize_t n=winansi_read(fd,dst,1);
        if(n!=1) return n;
        if(*(char *)dst=='e') shutdown(peer,SHUT_WR);
        if(*(char *)dst!='q' && *(char *)dst!='Q') return n;
        /* Keep the existing single-key commands. Only an explicit local
           q or quit followed by Enter takes the graceful exit path. */
        char word[4]={'q'};
        size_t length=1;
        full_write1_str("q");
        for(;;){
            char ch;
            n=winansi_read(fd,&ch,1);
            if(n!=1) return n;
            if(ch=='\r' || ch=='\n'){
                full_write1_str("\r\n");
                if((length==1 && word[0]=='q') || (length==4 && !memcmp(word,"quit",4))){
                    /* Send FIN before the applet restores the terminal.
                       Exiting with a live socket can reset the peer. */
                    shutdown(peer,SHUT_WR);
                    doexit(EXIT_SUCCESS);
                }
                break;
            }
            if(ch=='\b' || ch==127){
                if(length && length<=sizeof word){
                    length--;
                    full_write1_str("\b \b");
                }
            }else if(length<sizeof word && ch>=' ' && ch<127){
                word[length++]=ch>='A' && ch<='Z'?ch+('a'-'A'):ch;
                full_write(STDOUT_FILENO,&ch,1);
            }else length=sizeof word+1;
        }
    }
}

/* Keep the field names in the applet's I/O loop unchanged. */
#define winansi_read(fd,dst,count) nx_menu_read(fd,dst,count,G.conn_stdin2net.write_fd)
