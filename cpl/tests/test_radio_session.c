#include "cp_radio_session.h"
#include "cp_projection_listener.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>

struct cp_wireless { int unused; } ap;
struct bt_stack { int unused; } bt;
struct netif { int unused; } net;
struct cp_projection_listener { int unused; } listener;
struct cp_projection_conn { int unused; } conn;
static struct cp_wireless_ap_cfg ac;
static struct bt_stack_cfg bc;
static cp_projection_authorize_fn auth;
static void *auth_user;
static int alive, pending, conn_live, listener_live, ap_live, bt_live, fail_at, rejects, got;
static const uint8_t wifi_mac[6]={2,3,4,5,6,7}, ip[4]={192,168,50,2};
static int read_bt(struct cp_stream *s,uint8_t *b,size_t n,int timeout)
{ (void)s; assert(n && timeout==50); b[0]=42; return 1; }
static int write_bt(struct cp_stream *s,const uint8_t *b,size_t n)
{ (void)s; assert(n==1 && b[0]==42); return 0; }
static struct cp_stream stream={read_bt,write_bt,NULL};
static int rng(void *u,uint8_t *b,size_t n)
{ assert(u==(void *)1); memset(b,42,n); return 0; }
struct cp_wireless *cp_wireless_start_ap(struct rtl_usb *usb,const struct cp_wireless_ap_cfg *c)
{ uint8_t b; assert(usb && !ap_live && !c->random(c->user,&b,1) && b==42);
  if(fail_at==1){return NULL;} ac=*c; ap_live=alive=1; return &ap; }
int cp_wireless_ap_alive(struct cp_wireless *w) { assert(w==&ap); return alive; }
struct netif *cp_wireless_ap_netif(struct cp_wireless *w) { assert(w==&ap); return &net; }
void cp_wireless_stop(struct cp_wireless *w)
{ assert(w==&ap && ap_live && !listener_live && !conn_live && !bt_live); ap_live=alive=0; }
const char *cp_wireless_ipv4(const struct cp_wireless *w) { assert(w==&ap); return "192.168.50.1"; }
const char *cp_wireless_ssid(const struct cp_wireless *w) { assert(w==&ap); return "CIC"; }
const char *cp_wireless_passphrase(const struct cp_wireless *w) { assert(w==&ap); return "fresh-session"; }
const uint8_t *cp_wireless_bssid(const struct cp_wireless *w) { assert(w==&ap); return wifi_mac; }
int bt_sdp_service_valid(const struct bt_sdp_service *s) { return s->channel==5; }
struct bt_stack *bt_stack_start_service(struct bt_hci_usb *u,const struct bt_stack_cfg *c,
                       const struct bt_sdp_service *service,const uint8_t peer[6])
{ assert(u && listener_live && service->channel==5 && peer[0]==1);
  if(fail_at==3){return NULL;} bc=*c; bt_live=1; return &bt; }
void bt_stack_stop(struct bt_stack *b)
{ assert(b==&bt && bt_live && !conn_live && !listener_live); bt_live=0; }
struct cp_projection_listener *cp_projection_listener_open(struct netif *n,
     const uint8_t i[4],unsigned p,cp_projection_authorize_fn f,void *u)
{ assert(n==&net && ap_live && !bt_live && p==5288 && !memcmp(i,ip,4));
  if(fail_at==2){return NULL;} auth=f; auth_user=u; listener_live=1; return &listener; }
int cp_projection_listener_accept(struct cp_projection_listener *l,struct cp_projection_conn **out)
{ assert(l==&listener && listener_live); *out=NULL;
  if(!pending){return 0;} pending=0; if(!auth(auth_user,ip)){++rejects;return -2;}
  conn_live=1; *out=&conn; return 1; }
void cp_projection_listener_close(struct cp_projection_listener *l)
{ assert(l==&listener && listener_live && ap_live); listener_live=0; }
static int remote_read(void *u,unsigned char *b,unsigned n)
{ (void)u; (void)n; if(got)return 0; *b=23; got=1; return 1; }
static int remote_write(void *u,const unsigned char *b,unsigned n)
{ (void)u; assert(n==1 && *b==24); got=2; return 1; }
int cp_projection_conn_io(struct cp_projection_conn *c,struct cp_byte_io *io)
{ assert(c==&conn && conn_live); io->user=NULL; io->read=remote_read; io->write=remote_write; return 0; }
void cp_projection_conn_close(struct cp_projection_conn *c)
{ assert(c==&conn && conn_live && ap_live); conn_live=0; }

static struct cp_radio_cfg config(void)
{
    struct cp_radio_cfg c; memset(&c,0,sizeof(c));
    c.ap.profile.ssid="CIC"; c.ap.profile.subnet[0]=192; c.ap.profile.subnet[1]=168; c.ap.profile.subnet[2]=50;
    c.ap.random=rng; c.ap.user=(void *)1; c.bt.local_name="CIC"; c.bt.state_dir="/test";
    c.service.channel=5; memcpy(c.wifi_peer,wifi_mac,6); c.bt_peer[0]=1;
    c.port=5288; c.admission_ms=1000; c.idle_ms=100; c.stall_ms=50; return c;
}
static struct cp_radio_session *start(int fd[2],uint32_t t)
{
    struct cp_radio_cfg c=config();
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,fd));
    return cp_radio_start((void *)1,(void *)2,&c,fd[0],t);
}
static void closed(int fd[2])
{ char b; assert(fcntl(fd[0],F_GETFD)==-1 && read(fd[1],&b,1)==0); close(fd[1]); }
static void handshake(struct cp_radio_session *s)
{
    struct cp_radio_handoff h;
    uint8_t b;
    assert(cp_radio_take_handoff(s,&h,1)==0);
    bc.on_rfcomm_ready(bc.user,&stream,"01:00:00:00:00:00");
    assert(cp_radio_take_handoff(s,&h,2)==1 && h.port==5288 && !strcmp(h.passphrase,"fresh-session"));
    memset(&h,0,sizeof(h));
    assert(cp_radio_take_handoff(s,&h,2)==-1);
    assert(cp_radio_bootstrap_read(s,&b,1,3)==1 && b==42);
    assert(cp_radio_bootstrap_write(s,&b,1,3)==1);
    ac.on_sta_authorized(ac.user,wifi_mac);
}
int main(void)
{
    struct cp_radio_session *s; int fd[2],i; char b;
    for(i=1;i<=3;i++) {
        fail_at=i; assert(!start(fd,0)); assert(!ap_live&&!bt_live&&!listener_live);
        assert(fcntl(fd[0],F_GETFD)!=-1); close(fd[0]); close(fd[1]);
    }
    fail_at=0; s=start(fd,0); assert(s);
    assert(cp_radio_confirm(s,0)==-1);
    pending=1; assert(cp_radio_step(s,0)==0 && rejects==1);
    handshake(s);
    pending=1; assert(cp_radio_step(s,4)==0 && rejects==2);
    assert(!cp_radio_confirm(s,5));
    pending=1; assert(cp_radio_step(s,6)==1 && cp_radio_phase(s)==CP_RADIO_PROJECTING);
    assert(write(fd[1],"\030",1)==1);
    for(i=0;i<5;i++) assert(cp_radio_step(s,7+i)>=0);
    assert(read(fd[1],&b,1)==1 && b==23 && got==2);
    bc.on_rfcomm_closed(bc.user,"01:00:00:00:00:00");
    assert(cp_radio_step(s,20)==-1 && cp_radio_failure(s)==CP_RADIO_REVOKED);
    closed(fd); cp_radio_stop(s);
    s=start(fd,0xfffffff0u); assert(s);
    assert(cp_radio_step(s,0xfffffff0u+999u)==0);
    assert(cp_radio_step(s,0xfffffff0u+1000u)==-1 && cp_radio_failure(s)==CP_RADIO_TIMEOUT);
    closed(fd); cp_radio_stop(s);
    s=start(fd,0); assert(s); handshake(s);
    ac.on_sta_disconnected(ac.user,wifi_mac,1);
    assert(cp_radio_confirm(s,6)==-1 && cp_radio_failure(s)==CP_RADIO_REVOKED);
    closed(fd); cp_radio_stop(s);
    s=start(fd,0); assert(s); ac.on_sta_authorized(ac.user,wifi_mac);
    assert(cp_radio_step(s,1)==-1 && cp_radio_failure(s)==CP_RADIO_REVOKED);
    closed(fd); cp_radio_stop(s);
    s=start(fd,0); assert(s); alive=0;
    assert(cp_radio_step(s,1)==-1 && cp_radio_failure(s)==CP_RADIO_AP_LOST);
    closed(fd); cp_radio_stop(s);
    s=start(fd,0); assert(s);
    bc.on_rfcomm_ready(bc.user,&stream,"03:00:00:00:00:00");
    assert(cp_radio_step(s,1)==-1 && cp_radio_failure(s)==CP_RADIO_REVOKED);
    closed(fd); cp_radio_stop(s);
    s=start(fd,0); assert(s);
    {
        struct cp_radio_handoff h;
        const uint8_t wrong[6]={2,9,9,9,9,9};
        bc.on_rfcomm_ready(bc.user,&stream,"01:00:00:00:00:00");
        assert(cp_radio_take_handoff(s,&h,1)==1);
        memset(&h,0,sizeof(h));
        assert(cp_radio_confirm(s,2)==0);
        pending=1; assert(cp_radio_step(s,3)==0 && rejects==3);
        ac.on_sta_authorized(ac.user,wrong);
        assert(cp_radio_step(s,4)==-1 && cp_radio_failure(s)==CP_RADIO_REVOKED);
    }
    closed(fd); cp_radio_stop(s);
    s=start(fd,0); assert(s); cp_radio_stop(s); closed(fd);
    puts("radio session lifecycle: OK");
    return 0;
}
