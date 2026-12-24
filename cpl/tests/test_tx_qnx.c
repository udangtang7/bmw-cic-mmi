/* SPDX-License-Identifier: GPL-3.0-only
 * Exercise the QNX adapter through synthetic io-usb functions only. */
#include "tx_qnx.h"
#include "tx_bt.h"
#include "tx_packet.h"
#include "tx_usb_fixture.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

struct usbd_connection { int dummy; };
struct usbd_device { int iface; };
struct usbd_desc_node { size_t pos; };
struct usbd_pipe { int iface, ep; };
struct usbd_urb {
    uint8_t *data;
    _uint32 n, flags, done;
    _uint16 req, type, value, index;
    int kind;
};
static struct usbd_device devs[]={{0},{2}};
static struct usbd_desc_node inode;
static struct usbd_connection conn;
static int attached, opened, calls, live_dma, live_urbs, fail_at, op, fail_kind;
static unsigned ctrl_op, delivered, h2c_out;
static uint8_t stream[1700];
static size_t stream_len, stream_pos, stream_limit;
static int stream_ep;
static int fail(void) { return ++op==fail_at; }
static void clean(void) { assert(!attached && !opened && !live_dma && !live_urbs); }

int usbd_attach(struct usbd_connection *c,usbd_device_instance_t *inst,size_t extra,struct usbd_device **d)
{
    assert(c==&conn && !extra && (inst->iface==0 || inst->iface==2));
    if (fail()) return EIO;
    *d=&devs[inst->iface/2]; ++attached; return 0;
}
int usbd_detach(struct usbd_device *d) { assert(d && attached); --attached; return 0; }
usbd_device_descriptor_t *usbd_device_descriptor(struct usbd_device *d,struct usbd_desc_node **node)
{
    assert(d && node); *node=&inode;
    return fail()?NULL:(usbd_device_descriptor_t *)(void *)tx_usb_device_fixture;
}
usbd_interface_descriptor_t *usbd_interface_descriptor(struct usbd_device *d,_uint8 cfg,_uint8 iface,
                                                        _uint8 alt,struct usbd_desc_node **node)
{
    const uint8_t *p=tx_usb_config_fixture;
    assert(cfg==1 && iface==d->iface && !alt);
    if (fail()) return NULL;
    for (size_t i=0;i<sizeof tx_usb_config_fixture;i+=p[i]) {
        if (p[i+1]==4 && p[i+2]==iface) {
            inode.pos=i+9; *node=&inode;
            return (usbd_interface_descriptor_t *)(void *)(p+i);
        }
    }
    return NULL;
}
usbd_descriptors_t *usbd_parse_descriptors(struct usbd_device *d,struct usbd_desc_node *r,
                                           _uint8 type,int i,struct usbd_desc_node **child)
{
    static usbd_descriptors_t e;
    const uint8_t *p=tx_usb_config_fixture;
    size_t pos=r->pos+(size_t)i*7;
    assert(d && child && type==5 && r==&inode);
    if (pos+7>sizeof tx_usb_config_fixture || p[pos+1]!=5) return NULL;
    memcpy(&e.endpoint,p+pos,7);
    if (fail_kind==1 && e.endpoint.bEndpointAddress==0x0a) e.endpoint.bEndpointAddress=0x09;
    if (fail_kind==2 && e.endpoint.bEndpointAddress==0x81) e.endpoint.wMaxPacketSize=32;
    return &e;
}
int usbd_open_pipe(struct usbd_device *d,usbd_descriptors_t *desc,struct usbd_pipe **p)
{
    if (fail()) return EIO;
    *p=calloc(1,sizeof **p); assert(*p);
    (*p)->iface=d->iface;
    (*p)->ep=((const uint8_t *)desc)[1]==1?0:desc->endpoint.bEndpointAddress;
    ++opened; return 0;
}
int usbd_close_pipe(struct usbd_pipe *p) { assert(opened); free(p); --opened; return 0; }
void *usbd_alloc(size_t n) { if(fail())return NULL; ++live_dma; return calloc(1,n); }
void usbd_free(void *p) { assert(live_dma); --live_dma; free(p); }
struct usbd_urb *usbd_alloc_urb(struct usbd_urb *p)
{ assert(!p); if(fail())return NULL; ++live_urbs; return calloc(1,sizeof *p); }
struct usbd_urb *usbd_free_urb(struct usbd_urb *p)
{ assert(live_urbs); --live_urbs; free(p); return NULL; }
static int prepare(struct usbd_urb *u,_uint32 flags,void *p,_uint32 n,int k)
{
    assert(p && n>0); u->flags=flags; u->data=p; u->n=n; u->kind=k;
    return fail()?EIO:0;
}
int usbd_setup_vendor(struct usbd_urb *u,_uint32 flags,_uint16 req,_uint16 type,
                      _uint16 val,_uint16 idx,void *p,_uint32 n)
{
    u->req=req; u->type=type; u->value=val; u->index=idx;
    return prepare(u,flags,p,n,0);
}
int usbd_setup_bulk(struct usbd_urb *u,_uint32 f,void *p,_uint32 n)
{ return prepare(u,f,p,n,1); }
int usbd_setup_interrupt(struct usbd_urb *u,_uint32 f,void *p,_uint32 n)
{ return prepare(u,f,p,n,2); }

int usbd_io(struct usbd_urb *u,struct usbd_pipe *p,
            void (*cb)(struct usbd_urb *,struct usbd_pipe *,void *),void *arg,_uint32 ms)
{
    int in=(u->flags&URB_DIR_IN)!=0;
    assert(!cb && !arg && ms && ms<=1000);
    ++calls;
    if (fail() || fail_kind==3) return EIO;
    if (fail_kind==4) return ETIMEDOUT;
    u->done=u->n;
    if (stream_ep && p->ep==stream_ep) {
        size_t left=stream_len-stream_pos;
        assert(in && !p->iface && u->n==(stream_ep==0x81?16:512));
        if (!left || stream_pos==stream_limit) return ETIMEDOUT;
        if (left>u->n) left=u->n;
        if (stream_pos+left>stream_limit) left=stream_limit-stream_pos;
        memcpy(u->data,stream+stream_pos,left);
        stream_pos+=left;
        u->done=(_uint32)left;
        return 0;
    }
    switch(p->ep) {
    case 0:
        assert(!u->kind);
        if (u->req==6) {
            assert(p->iface==2 && in && u->value==0x0200 && !u->index && !u->type);
            assert(u->n==9 || u->n==sizeof tx_usb_config_fixture);
            memcpy(u->data,tx_usb_config_fixture,u->n);
            if (fail_kind==5) u->done--;
            if (fail_kind==8 && u->n>9) u->data[6]^=1;
        } else if (u->type==0x20) {
            assert(!p->iface && !in && !u->req && u->n==3);
            ctrl_op=u->data[0]+256u*u->data[1];
        } else {
            assert(p->iface==2 && u->type==0x40 && u->req==5 && u->n==4);
            assert(u->index==0x12 && u->value==0x3450);
            if (in) memcpy(u->data,"\x01\x23\x45\x67",4);
            else assert(!memcmp(u->data,"\x01\x23\x45\x67",4));
        }
        break;
    case 0x81: {
        const uint8_t version[]={14,12,1,1,16,0,12,11,0,12,0x5d,0,0x51,0x88};
        const uint8_t rom[]={14,5,1,0x6d,0xfc,0,0};
        assert(u->kind==2 && !p->iface && in && u->n>=14);
        assert(ctrl_op==0x1001 || ctrl_op==0xfc6d);
        u->done=ctrl_op==0x1001?sizeof(version):sizeof(rom);
        memcpy(u->data,ctrl_op==0x1001?version:rom,u->done);
        if (fail_kind==6) u->data[1]=255;
        break;
    }
    case 0x07:
        assert(p->iface==2 && !in && u->kind==1 && u->n==516);
        ++h2c_out; break;
    case 0x84:
        assert(p->iface==2 && in && u->kind==1 && u->n>=24);
        u->data[0]=3; u->data[3]=10; memcpy(u->data+16,"c2h",3); u->done=24; break;
    case 0x02: case 0x82:
        assert(!p->iface && u->kind==1 && u->n>=6);
        if (in) memcpy(u->data,"\x01\x00\x02\x00hi",6);
        else assert(!memcmp(u->data,"\x01\x00\x02\x00hi",6));
        u->done=6; break;
    default: abort();
    }
    return 0;
}
int usbd_urb_status(struct usbd_urb *u,_uint32 *status,_uint32 *n)
{
    *status=USBD_STATUS_CMP;
    *n=fail_kind==7 ? u->n+1 : u->done;
    return fail()?EIO:0;
}

static int rx(void *user,const struct tx10ub_rx_packet *p)
{
    assert(user==&delivered && p->type==TX10UB_RX_C2H && p->len==3 && !memcmp(p->data,"c2h",3));
    ++delivered; return 0;
}
int main(void)
{
    usbd_device_instance_t bt={1,2,7,{TX_USB_VID,TX_USB_PID,0xef,2,1},1,0,0}, wl=bt;
    struct tx_qnx q={0};
    struct tx_bt_identity ident;
    uint8_t buf[1024], payload[488]={0};
    size_t n=0;
    uint32_t value=0;
    int before,steps;
    wl.iface=2;
    wl.generation++;
    assert(tx_qnx_open(&q,&conn,&bt,&wl) && !op); wl.generation--;
    wl.ident.device=0x013c;
    assert(tx_qnx_open(&q,&conn,&bt,&wl) && !op); wl.ident.device=TX_USB_PID;
    assert(!tx_qnx_open(&q,&conn,&bt,&wl) && attached==2 && opened==13);
    steps=op;
    assert(tx_qnx_open(&q,&conn,&bt,&wl) && attached==2);
    assert(tx_bt_probe(&q.hci,TX_USB_VID,TX_USB_PID,&ident)==TX_BT_OK && ident.lmp_subver==0x8851);
    assert(!q.hci.send_acl(&q.hci,(const uint8_t *)"\x01\x00\x02\x00hi",6));
    assert(q.hci.recv_acl(&q.hci,buf,sizeof(buf),200)==6);
    assert(!tx_usb_read(&q.wifi,0x123450,4,&value) && value==0x67452301);
    assert(!tx_usb_write(&q.wifi,0x123450,4,value));
    n=tx10ub_build_h2c(buf,sizeof(buf),payload,sizeof(payload),0);
    assert(n==516 && !tx_usb_send(&q.wifi,TX_USB_H2C,buf,n) && h2c_out==1);
    assert(!tx_usb_receive(&q.wifi,buf,sizeof(buf),&n) && n==24);
    assert(tx10ub_parse_rx(buf,n,rx,&delivered)==1 && delivered==1);
    /* One full interrupt packet, then a split Link Key Notification
     * with a timeout between fragments and the beginning of another event. */
    stream_ep=0x81; stream_limit=32; stream_len=44;
    stream[0]=0xff; stream[1]=14; stream[16]=0x18; stream[17]=23;
    stream[40]=0xa5; stream[41]=0x10; stream[42]=1; stream[43]=0x42;
    before=calls;
    assert(q.hci.recv_evt(&q.hci,buf,sizeof(buf),200)==16 && calls==before+1);
    assert(!q.hci.recv_evt(&q.hci,buf,sizeof(buf),200) && q.evt_used==16);
    stream_limit=stream_len;
    assert(q.hci.recv_evt(&q.hci,buf,sizeof(buf),200)==25 && buf[24]==0xa5);
    before=calls;
    assert(q.hci.recv_evt(&q.hci,buf,sizeof(buf),200)==3 && buf[2]==0x42 && before==calls);
    memset(stream,0,sizeof stream);
    stream_pos=0; stream_limit=stream_len=257; stream[0]=0xff; stream[1]=255;
    assert(q.hci.recv_evt(&q.hci,buf,sizeof(buf),200)==257);
    /* Split ACL header, maximum frame, two coalesced packets. */
    stream_ep=0x82; stream_pos=0; stream_limit=3; stream_len=1051;
    stream[2]=12; stream[3]=4; stream[1039]=0x33;
    stream[1042]=1; stream[1044]=0xaa;
    stream[1047]=2; stream[1050]=0xbb;
    assert(!q.hci.recv_acl(&q.hci,buf,sizeof(buf),200) && q.acl_used==3);
    stream_limit=stream_len;
    {
        uint8_t large[1040];
        assert(q.hci.recv_acl(&q.hci,large,sizeof(large),200)==1040 && large[1039]==0x33);
    }
    before=calls;
    assert(q.hci.recv_acl(&q.hci,buf,sizeof(buf),200)==5 && buf[4]==0xaa);
    assert(q.hci.recv_acl(&q.hci,buf,sizeof(buf),200)==6 && buf[5]==0xbb && before==calls);
    stream_ep=0;
    fail_kind=4;
    assert(!q.hci.recv_evt(&q.hci,buf,sizeof(buf),200) && q.live);
    fail_kind=6;
    assert(q.hci.recv_evt(&q.hci,buf,16,200)<0 && !q.live);
    before=calls; assert(tx_usb_read(&q.wifi,0x123450,4,&value) && before==calls);
    q.hci.close(&q.hci);
    tx_qnx_close(&q); clean();
    for(int k=1;k<=8;k++) {
        if (k==4 || k==6) continue;
        fail_kind=k;
        assert(tx_qnx_open(&q,&conn,&bt,&wl)); clean();
    }
    fail_kind=0;
    for(fail_at=1;fail_at<=steps;fail_at++) {
        op=0; assert(tx_qnx_open(&q,&conn,&bt,&wl)); clean();
    }
    fail_at=0;
    assert(!tx_qnx_open(&q,&conn,&bt,&wl));
    fail_kind=3;
    assert(tx_usb_receive(&q.wifi,buf,sizeof(buf),&n) && !q.live);
    tx_qnx_close(&q); clean();
    fail_kind=0;
    assert(!tx_qnx_open(&q,&conn,&bt,&wl));
    before=calls;
    assert(tx_usb_send(&q.wifi,TX_USB_ACH0,buf,512) && !q.live);
    assert(q.hci.recv_evt(&q.hci,buf,sizeof(buf),200)<0 && before==calls);
    tx_qnx_close(&q); clean();
    printf("PASS TX10UB fake io-usb: HCI, WLAN registers, H2C/C2H, %d setup failures, teardown\n",steps);
    return 0;
}
