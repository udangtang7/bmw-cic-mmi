#include "aa_core.h"
#include "aa_usb.h"
#include "cicaa_radio_api.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
int cicaa_start(void);
int cicaa_busy(void);
const char *cicaa_result(void);
int cicaa_entropy(void *,unsigned char *,size_t,size_t *);
static int wired,opens,closes,sessions;
int aa_usb_open(aa_log_fn lg,aa_status_fn st,int wait,aa_transport_t *t)
{(void)lg;(void)st;(void)wait;memset(t,0,sizeof(*t));++opens;return 0;}
void aa_usb_close(void){++closes;}
int aa_session(aa_transport_t *t,const aa_pki_t *p,aa_log_fn lg,aa_status_fn st,char *s,size_t n)
{
    unsigned char b[4096];size_t got;unsigned i;
    (void)lg;(void)st;
    assert(p->crt_len==5&&p->key_len==5);
    ++sessions;
    if(!wired){
        assert(cicaa_entropy(0,b,64,&got)==0&&got==64);
        for(i=0;i<64;i++)assert(b[i]==(unsigned char)i);
        assert(cicaa_entropy(0,b,4032,&got)==0&&got==4032);
        for(i=0;i<4032;i++)assert(b[i]==(unsigned char)(i+64));
        assert(cicaa_entropy(0,b,1,&got)!=0&&got==0);
        assert(t->send(t->ctx,(unsigned char *)"\030",1)==1);
        assert(t->recv(t->ctx,b,1,1000)==1&&b[0]==23);
    }
    snprintf(s,n,"worker test");return 7;
}
static void wait_done(void)
{
    unsigned i;struct timespec t={0,10000000};
    for(i=0;i<500&&cicaa_busy();i++)nanosleep(&t,0);
    assert(!cicaa_busy());
}
int main(int argc,char **argv)
{
    int seed[2],ctl,projection,i,short_seed;unsigned char b[4096];
    assert(argc==4);
    ctl=atoi(argv[1]);projection=atoi(argv[2]);short_seed=atoi(argv[3]);
    wired=1;assert(cicaa_start()==0);wait_done();
    assert(opens==1&&closes==1&&sessions==1);
    wired=0;assert(socketpair(AF_UNIX,SOCK_STREAM,0,seed)==0);
    for(i=0;i<4096;i++)b[i]=(unsigned char)i;
    assert(write(seed[1],b,short_seed==1?10:4096)==(short_seed==1?10:4096));close(seed[1]);
    assert(cicaa_start_wireless_fds(ctl,ctl,seed[0])==-1);
    assert(cicaa_start_wireless_fds(ctl,projection,seed[0])==0);
    if(short_seed==2)assert(cicaa_cancel_wireless_pending()==1);
    else if(!short_seed)assert(cicaa_start()==1);
    wait_done();
    assert(opens==1&&closes==1);
    assert(fcntl(ctl,F_GETFD)==-1&&fcntl(projection,F_GETFD)==-1&&fcntl(seed[0],F_GETFD)==-1);
    assert(sessions==(short_seed?1:2));
    assert(strstr(cicaa_result(),short_seed?"bootstrap failed":"stage 7/7"));
    puts("worker: USB isolation, fd cleanup, entropy and AA entrypoint verified");return 0;
}
