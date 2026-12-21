/* Standalone single-threaded supervisor; no HMI or radio/protocol objects. */
#include "radio_owner_lock.h"
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>

#define SEED_BYTES 4096u
#define GRACE_MS 3000
static volatile sig_atomic_t stopped;
static void on_signal(int s){(void)s;stopped=1;}
static int64_t now_ms(void)
{
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t))return -1;
    return (int64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
static void nap(void){struct timespec t={0,10000000};nanosleep(&t,NULL);}
static void wipe(void *ptr,unsigned n){volatile unsigned char *p=ptr;while(n--)*p++=0;}
static int uint_arg(const char *s,unsigned max,unsigned *out)
{
    unsigned v=0,d;
    if(!s||!*s)return -1;
    for(;*s;s++){
        if(*s<'0'||*s>'9')return -1;
        d=(unsigned)(*s-'0');if(d>max||v>(max-d)/10)return -1;v=v*10+d;
    }
    *out=v;return 0;
}
static int nonblocking(int fd)
{int f=fcntl(fd,F_GETFL,0);return f<0?-1:fcntl(fd,F_SETFL,f|O_NONBLOCK);}
static int cloexec(int fd){return fcntl(fd,F_SETFD,FD_CLOEXEC);}
static int secure_executable(const char *path)
{
    struct stat s;
    return path[0]=='/'&&!stat(path,&s)&&S_ISREG(s.st_mode)&&
           (s.st_uid==0||s.st_uid==geteuid())&&!(s.st_mode&022)&&!access(path,X_OK);
}
static int wait_ready(int fd,short events,int64_t deadline)
{
    struct pollfd p;
    while(!stopped){
        int64_t now=now_ms();int rc;
        if(now<0||now>=deadline)return -1;
        p.fd=fd;p.events=events;p.revents=0;
        rc=poll(&p,1,(int)(deadline-now>50?50:deadline-now));
        if(rc<0&&errno==EINTR)continue;
        if(rc<0)return -1;
        if(rc>0)return (p.revents&events)?0:-1;
    }
    return -1;
}
static int entropy_open(const char *arg)
{
    unsigned n;int fd;struct stat s;
    if(!strcmp(arg,"system")){
        fd=open("/dev/urandom",O_RDONLY|O_NONBLOCK);
        if(fd<0)return -1;
        if(fstat(fd,&s)||!S_ISCHR(s.st_mode)){close(fd);return -1;}
    }else{
        if(uint_arg(arg,65535,&n)||n<3)return -1;
        fd=(int)n;
        if(fstat(fd,&s)||(!S_ISFIFO(s.st_mode)&&!S_ISSOCK(s.st_mode)))return -1;
    }
    if(nonblocking(fd)||cloexec(fd)){close(fd);return -1;}
    return fd;
}
static int entropy_read(int fd,unsigned char *seed)
{
    unsigned used=0;int64_t start=now_ms();
    if(start<0)return -1;
    while(used<SEED_BYTES&&!stopped){
        ssize_t n;
        if(wait_ready(fd,POLLIN,start+3000))return -1;
        n=read(fd,seed+used,SEED_BYTES-used);
        if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
        if(n<=0)return -1;
        used+=(unsigned)n;
    }
    return used==SEED_BYTES&&!stopped?0:-1;
}
static int send_seed(int fd,const unsigned char *seed)
{
    unsigned used=0;int64_t start=now_ms();
    if(start<0||nonblocking(fd))return -1;
#ifndef MSG_NOSIGNAL
#ifdef SO_NOSIGPIPE
    {int one=1;if(setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&one,sizeof(one)))return -1;}
#else
    return -1;
#endif
#endif
    while(used<SEED_BYTES&&!stopped){
        ssize_t n;
        if(wait_ready(fd,POLLOUT,start+1000))return -1;
#ifdef MSG_NOSIGNAL
        n=send(fd,seed+used,SEED_BYTES-used,MSG_NOSIGNAL);
#else
        n=send(fd,seed+used,SEED_BYTES-used,0);
#endif
        if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
        if(n<=0)return -1;
        used+=(unsigned)n;
    }
    return used==SEED_BYTES&&!stopped?0:-1;
}
static int provider_free(int lock)
{
    struct flock l;
    memset(&l,0,sizeof(l));l.l_type=F_WRLCK;l.l_whence=SEEK_SET;l.l_start=1;l.l_len=1;
    return fcntl(lock,F_GETLK,&l)==0&&l.l_type==F_UNLCK;
}
static int make_pair(int p[2],int pipe_only)
{
    if(pipe_only?pipe(p):socketpair(AF_UNIX,SOCK_STREAM,0,p))return -1;
    if(cloexec(p[0])||cloexec(p[1])){
        close(p[0]);close(p[1]);p[0]=p[1]=-1;return -1;
    }
    return 0;
}
static int kept(int fd,const int *keep,unsigned count)
{unsigned i;for(i=0;i<count;i++)if(fd==keep[i])return 1;return 0;}
/* No other threads. Close all nonstandard descriptors in each child,
 * including unknown inherited descriptors. Never invoke a shell. */
static pid_t spawn(char *const args[],const int *keep,unsigned n,long maxfd)
{
    pid_t pid=fork();
    if(!pid){
        int fd;unsigned i;
        for(fd=3;fd<maxfd;fd++)if(!kept(fd,keep,n))close(fd);
        for(i=0;i<n;i++)if(fcntl(keep[i],F_SETFD,0)<0)_exit(127);
        execv(args[0],args);_exit(127);
    }
    return pid;
}
struct children {pid_t pid[2];int status[2],done[2];};
static int reap(struct children *c,int i)
{
    pid_t p;
    if(c->done[i]||c->pid[i]<=0)return 0;
    p=waitpid(c->pid[i],&c->status[i],WNOHANG);
    if(p==c->pid[i]){c->done[i]=1;return 1;}
    if(p<0&&errno!=EINTR){c->done[i]=1;c->status[i]=-1;return -1;}
    return 0;
}
static int alive(struct children *c,int i){return c->pid[i]>0&&!c->done[i];}
static int stop_children(struct children *c)
{
    int i,forced=0;int64_t start=now_ms(),now;
    for(i=0;i<2;i++)if(alive(c,i))kill(c->pid[i],SIGTERM);
    while(alive(c,0)||alive(c,1)){
        for(i=0;i<2;i++)if(reap(c,i)<0)forced=1;
        if(!alive(c,0)&&!alive(c,1))break;
        now=now_ms();
        if(start<0||now<0||now-start>=GRACE_MS)break;
        nap();
    }
    for(i=0;i<2;i++)if(alive(c,i)){
        pid_t p;
        forced=1;kill(c->pid[i],SIGKILL);
        do{p=waitpid(c->pid[i],&c->status[i],0);}while(p<0&&errno==EINTR);
        c->done[i]=1;
    }
    return forced?-1:0;
}
static void close_fd(int *fd){if(*fd>=0){close(*fd);*fd=-1;}}
/* 0 successful AA client exit, 1 retryable; -1 permanent or uncertain cleanup. */
static int attempt(char **argv,int entropy,int lock,long maxfd)
{
    unsigned char seed[SEED_BYTES];
    int p[4][2]={{-1,-1},{-1,-1},{-1,-1},{-1,-1}};
    int i,j,pk[4],ak[2],result=-1,first=-1,cleanup;
    char fd_text[6][16];
    char *provider[15],*aa[4];
    struct children c;memset(&c,0,sizeof(c));
    memset(seed,0,sizeof(seed));
    if(!provider_free(lock)||entropy_read(entropy,seed))goto done;
    for(i=0;i<4;i++)if(make_pair(p[i],i==3))goto done;
    if(send_seed(p[2][1],seed))goto done;
    wipe(seed,sizeof(seed));close_fd(&p[2][1]);
    pk[0]=p[0][0];pk[1]=p[1][0];pk[2]=p[2][0];pk[3]=p[3][0];
    ak[0]=p[0][1];ak[1]=p[1][1];
    for(i=0;i<4;i++)snprintf(fd_text[i],sizeof(fd_text[i]),"%d",pk[i]);
    for(i=0;i<2;i++)snprintf(fd_text[i+4],sizeof(fd_text[i+4]),"%d",ak[i]);
    provider[0]=argv[1];provider[1]=fd_text[0];provider[2]=fd_text[1];provider[3]=fd_text[2];
    for(i=0;i<8;i++)provider[i+4]=argv[i+6];
    provider[12]=fd_text[3];provider[13]=argv[3];provider[14]=NULL;
    aa[0]=argv[2];aa[1]=fd_text[4];aa[2]=fd_text[5];aa[3]=NULL;
    if(stopped)goto done;
    c.pid[0]=spawn(provider,pk,4,maxfd);
    if(c.pid[0]<0)goto done;
    c.pid[1]=spawn(aa,ak,2,maxfd);
    if(c.pid[1]<0)goto done;
    /* Only the parent keeps the silent watchdog write end. */
    for(i=0;i<3;i++)for(j=0;j<2;j++)close_fd(&p[i][j]);
    close_fd(&p[3][0]);
    while(!stopped){
        int r0=reap(&c,0),r1=reap(&c,1);
        if(r0<0||r1<0)break;
        if(c.done[0]||c.done[1]){
            first=c.done[1]?1:0;break;
        }
        nap();
    }
    if(first>=0&&WIFEXITED(c.status[first])){
        int code=WEXITSTATUS(c.status[first]);
        if(code!=2&&code!=127)result=(first==1&&code==0)?0:1;
    }
done:
    wipe(seed,sizeof(seed));
    /* Revoke before sending SIGTERM; keep lock until every child is reaped. */
    for(i=0;i<4;i++)for(j=0;j<2;j++)close_fd(&p[i][j]);
    cleanup=stop_children(&c);
    if(cleanup||!provider_free(lock))return -1;
    if(stopped)return 0;
    /* Catch configuration/exec failure from either child, not only first. */
    for(i=0;i<2;i++)if(c.done[i]&&c.status[i]>=0&&WIFEXITED(c.status[i])&&
        (WEXITSTATUS(c.status[i])==2||WEXITSTATUS(c.status[i])==127))return -1;
    if(result==1&&c.done[1]&&c.status[1]>=0&&WIFEXITED(c.status[1])&&WEXITSTATUS(c.status[1])==0)return 0;
    return result;
}
int main(int argc,char **argv)
{
    struct sigaction action;sigset_t mask;unsigned attempts,i;int lock=-1,entropy=-1,result=1,last=-1;long maxfd;
    if(argc!=14||!secure_executable(argv[1])||!secure_executable(argv[2])||argv[3][0]!='/'||
       uint_arg(argv[5],10,&attempts)||!attempts){
        fprintf(stderr,"usage: cic-radio-supervisor PROVIDER_PATH AA_CLIENT_PATH LOCK_FILE ENTROPY_FD_OR_system ATTEMPTS BT_MAC WIFI_MAC SDP_UUID_HEX RFCOMM_CHANNEL SSID FW_DIR BOND_DIR TCP_PORT\n");
        return 2;
    }
    for(i=0;i<3;i++)if(fcntl((int)i,F_GETFD)<0)return 2;
    maxfd=sysconf(_SC_OPEN_MAX);if(maxfd<16||maxfd>INT_MAX)return 2;
    memset(&action,0,sizeof(action));action.sa_handler=on_signal;sigemptyset(&action.sa_mask);
    if(sigaction(SIGTERM,&action,NULL)||sigaction(SIGINT,&action,NULL))return 1;
    action.sa_handler=SIG_DFL;if(sigaction(SIGCHLD,&action,NULL))return 1;
    sigemptyset(&mask);sigaddset(&mask,SIGTERM);sigaddset(&mask,SIGINT);sigaddset(&mask,SIGCHLD);
    if(sigprocmask(SIG_UNBLOCK,&mask,NULL))return 1;
    lock=radio_lock_open(argv[3],0);
    if(lock<0){fprintf(stderr,"radio supervisor: owner lock unavailable\n");goto done;}
    entropy=entropy_open(argv[4]);
    if(entropy<0){fprintf(stderr,"radio supervisor: secure entropy unavailable\n");goto done;}
    for(i=0;i<attempts&&!stopped;i++){
        int64_t start,now;
        last=attempt(argv,entropy,lock,maxfd);
        if(last<0){fprintf(stderr,"radio supervisor: startup or cleanup failed; no retry\n");goto done;}
        if(i+1==attempts||stopped)break;
        /* Bounded exponential retry; no overlapping radio sessions. */
        start=now_ms();if(start<0)goto done;
        do{nap();now=now_ms();if(now<0)goto done;}
        while(!stopped&&now-start<(int64_t)(1000u<<(i<3?i:3)));
    }
    result=stopped||last==0?0:1;
done:
    if(entropy>=0)close(entropy);
    if(lock>=0)close(lock);
    return result;
}
