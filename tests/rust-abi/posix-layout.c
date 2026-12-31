#include <stddef.h>
#include <dirent.h>
#include <signal.h>
#include <sync/pthread.h>
#include <sys/un.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pwd.h>

int check_posix_layout(const size_t *fields,size_t count)
{
    static const size_t expected[]={
        sizeof(struct dirent),offsetof(struct dirent,d_name),offsetof(struct dirent,d_type),
        sizeof(struct iovec),offsetof(struct iovec,iov_len),sizeof(struct passwd),
        sizeof(sigset_t),sizeof(struct sigaction),offsetof(struct sigaction,sa_mask),
        offsetof(struct sigaction,sa_flags),SIGUSR1,SIG_BLOCK,SA_RESTART,
        sizeof(pthread_t),sizeof(pthread_key_t),sizeof(pthread_mutex_t),_Alignof(pthread_mutex_t),
        sizeof(pthread_cond_t),sizeof(pthread_once_t),sizeof(pthread_mutexattr_t),
        sizeof(struct sockaddr),sizeof(struct sockaddr_un),sizeof(struct sockaddr_storage),
        _Alignof(struct sockaddr_storage),sizeof(struct sockaddr_in),sizeof(struct sockaddr_in6),
        offsetof(struct sockaddr_in6,sin6_scope_id),sizeof(struct addrinfo),
        offsetof(struct addrinfo,ai_addr),offsetof(struct addrinfo,ai_canonname),
        sizeof(struct msghdr),offsetof(struct msghdr,msg_flags),sizeof(struct cmsghdr),
        AF_INET6,SOCK_STREAM,SOL_SOCKET,MSG_NOSIGNAL
    };
    if(count!=sizeof expected/sizeof *expected) return -1;
    for(size_t i=0;i<count;i++) if(fields[i]!=expected[i]) return (int)i+1;
    return 0;
}
