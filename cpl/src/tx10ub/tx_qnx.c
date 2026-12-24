/* SPDX-License-Identifier: GPL-3.0-or-later
 * Isolated RTL8851BU lab binding. All addresses are taken from a validated
 * high-speed configuration and rechecked against the attached interface.
 * No fallback to 8821C hardware, bus reset, modeswitch, or kernel detach. */
#ifdef CIC_TX10UB_LAB
#include "tx_qnx.h"
#include <string.h>
#include <errno.h>
#include <time.h>

enum { HCI=0, WLAN=1, MS=500, CFG_MAX=1024, CTL=0, BULK=1, EVENT=2 };

static uint16_t le(const uint8_t *p)
{
    return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

/* io-usb owns the DMA buffer only during a synchronous call. Report short
 * IN results to the framing layer. A short control or OUT is never success. */
static int transfer(struct tx_qnx *q, struct usbd_pipe *pipe, int kind, int in,
                    const struct tx_usb_setup *req, void *dst, const void *src,
                    size_t len, int timeout)
{
    struct usbd_urb *urb;
    void *buf;
    _uint32 status=0, got=0;
    _uint32 flags=in ? URB_DIR_IN | URB_SHORT_XFER_OK : URB_DIR_OUT;
    int rc, n=-1;
    if (!q || !q->live || !pipe || !len || len>TX_USB_MAX_BULK ||
        (in ? !dst : !src) || timeout<1 || timeout>5000)
        return -1;
    urb=usbd_alloc_urb(NULL);
    buf=usbd_alloc(len);
    if (!buf || !urb) goto done;
    if (!in) memcpy(buf,src,len);
    if (kind==CTL)
        rc=usbd_setup_vendor(urb,flags,req->request,req->request_type & 0x7fu,
                             req->value,req->index,buf,(_uint32)len);
    else if (kind==EVENT)
        rc=usbd_setup_interrupt(urb,flags,buf,(_uint32)len);
    else
        rc=usbd_setup_bulk(urb,flags,buf,(_uint32)len);
    if (rc!=EOK) goto done;
    rc=usbd_io(urb,pipe,NULL,NULL,(_uint32)timeout);
    if (rc==ETIMEDOUT && in && kind!=CTL) { n=0; goto done; }
    if (rc!=EOK || usbd_urb_status(urb,&status,&got)!=EOK ||
        (status & USBD_URB_STATUS_MASK)!=USBD_STATUS_CMP || got>len ||
        ((!in || kind==CTL) && got!=len)) goto done;
    if (in && got) memcpy(dst,buf,got);
    n=(int)got;
done:
    if (buf) usbd_free(buf);
    if (urb) usbd_free_urb(urb);
    if (n<0) q->live=0;
    return n;
}
static int control(void *ctx,const struct tx_usb_setup *r,uint8_t *p)
{
    struct tx_qnx *q=ctx;
    if (!r || (r->request_type!=0xc0 && r->request_type!=0x40) || r->request!=5 ||
        (r->length!=1 && r->length!=2 && r->length!=4) || r->index>255) return -1;
    return transfer(q,q->ctl[WLAN],CTL,r->request_type==0xc0,r,p,p,r->length,MS);
}
static int bulk_out(void *ctx,uint8_t ep,const uint8_t *p,size_t n,int zlp)
{
    struct tx_qnx *q=ctx;
    /* The shim has no single-URB OUT ZLP flag. Never split a ZLP off an
     * ongoing transfer. H2C commands have their own documented padding. */
    if (zlp || ep>=16 || ep==q->wifi.layout.bt_acl_out) {
        q->live=0;
        return -1;
    }
    return transfer(q,q->out[ep],BULK,0,NULL,NULL,p,n,MS);
}
static int bulk_in(void *ctx,uint8_t ep,uint8_t *p,size_t cap)
{
    struct tx_qnx *q=ctx;
    if (ep!=q->wifi.layout.wlan_in) return -1;
    return transfer(q,q->in[ep&15],BULK,1,NULL,p,NULL,cap,MS);
}

static int hci_cmd(struct bt_hci_usb *h,const uint8_t *p,size_t n)
{
    struct tx_qnx *q=(struct tx_qnx *)h;
    struct tx_usb_setup r={0x20,0,0,0,(uint16_t)n};
    if (!p || n<3 || n!=3u+p[2]) return -1;
    return transfer(q,q->ctl[HCI],CTL,0,&r,NULL,p,n,MS)==(int)n ? 0 : -1;
}
static int now_ms(uint32_t *out)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC,&ts)) return -1;
    *out=(uint32_t)ts.tv_sec*1000u + (uint32_t)(ts.tv_nsec/1000000L);
    return 0;
}

/* Request one endpoint packet at a time. A multiple of MPS can otherwise
 * block until another event arrives. Use HCI lengths across short reads
 * and keep a following frame, even its partial header, for the next call. */
static int hci_read_frame(struct tx_qnx *q,int evt,uint8_t *p,size_t cap,int timeout)
{
    uint8_t *buf=evt ? q->evt : q->acl;
    size_t *used=evt ? &q->evt_used : &q->acl_used;
    size_t head=evt ? 2u : 4u, mps=evt ? 16u : TX_USB_MPS;
    size_t limit=evt ? sizeof(q->evt)-mps : sizeof(q->acl)-mps;
    uint8_t ep=evt ? q->wifi.layout.bt_event_in : q->wifi.layout.bt_acl_in;
    uint32_t start, now;
    if (!q->live || !p || cap<head || timeout<1 || timeout>5000) return -1;
    if (now_ms(&start)) goto fail;
    for (;;) {
        int got;
        if (*used>=head) {
            size_t need=head+(evt ? buf[1] : le(buf+2));
            if (need>limit || need>cap) goto fail;
            if (*used>=need) {
                memcpy(p,buf,need);
                *used-=need;
                memmove(buf,buf+need,*used);
                return (int)need;
            }
        }
        if (now_ms(&now)) goto fail;
        if (now-start>=(uint32_t)timeout) return 0;
        got=transfer(q,q->in[ep&15],evt ? EVENT : BULK,1,NULL,buf+*used,NULL,
                     mps,timeout-(int)(now-start));
        if (got<=0) return got;
        *used+=(size_t)got;
    }
fail:
    q->live=0;
    return -1;
}
static int hci_evt(struct bt_hci_usb *h,uint8_t *p,size_t n,int timeout)
{
    return hci_read_frame((struct tx_qnx *)h,1,p,n,timeout);
}
static int hci_send(struct bt_hci_usb *h,const uint8_t *p,size_t n)
{
    struct tx_qnx *q=(struct tx_qnx *)h;
    if (!p || n<4 || n!=4u+le(p+2)) return -1;
    return transfer(q,q->out[q->wifi.layout.bt_acl_out&15],BULK,0,NULL,NULL,p,n,MS)==(int)n ? 0 : -1;
}
static int hci_recv(struct bt_hci_usb *h,uint8_t *p,size_t n,int timeout)
{
    return hci_read_frame((struct tx_qnx *)h,0,p,n,timeout);
}
static void hci_close(struct bt_hci_usb *h) { tx_qnx_close((struct tx_qnx *)h); }

static int open_eps(struct tx_qnx *q,unsigned which)
{
    struct tx_usb_layout *l=&q->wifi.layout;
    struct usbd_device *dev=q->dev[which];
    struct usbd_desc_node *root=NULL,*node=NULL;
    usbd_descriptors_t *d;
    uint8_t num=which==HCI ? l->hci_if : l->wlan_if;
    const uint8_t *iface=(const uint8_t *)usbd_interface_descriptor(dev,l->config,num,0,&root);
    unsigned i=0, count=which==HCI ? 3 : 1+TX_USB_OUT_COUNT;
    if (!iface || !root || iface[0]!=9 || iface[1]!=4 || iface[2]!=num || iface[3] ||
        iface[4]!=count || iface[5]!=(which==HCI?0xe0:0xff) ||
        iface[6]!=(which==HCI?1:0xff) || iface[7]!=(which==HCI?1:0xff)) return -1;
    while ((d=usbd_parse_descriptors(dev,root,USB_DESC_ENDPOINT,(int)i,&node))!=NULL) {
        uint8_t ep=d->endpoint.bEndpointAddress;
        unsigned e=ep&15, j;
        struct usbd_pipe **pipe=ep&0x80 ? &q->in[e] : &q->out[e];
        int event=which==HCI && ep==l->bt_event_in;
        if (i>=count || !e || *pipe || (ep&0x70) ||
            d->endpoint.bLength<7 || d->endpoint.bDescriptorType!=USB_DESC_ENDPOINT ||
            d->endpoint.bmAttributes!=(event?USB_ATTRIB_INTERRUPT:USB_ATTRIB_BULK) ||
            d->endpoint.wMaxPacketSize!=(event?16:TX_USB_MPS)) return -1;
        if (which==HCI) {
            if (!event && ep!=l->bt_acl_in && ep!=l->bt_acl_out) return -1;
        } else if (ep!=l->wlan_in) {
            for (j=0;j<TX_USB_OUT_COUNT && ep!=l->wlan_out[j];j++) {}
            if (j==TX_USB_OUT_COUNT) return -1;
        }
        if (usbd_open_pipe(dev,d,pipe)!=EOK || !*pipe) return -1;
        ++i;
    }
    return i==count ? 0 : -1;
}

void tx_qnx_close(struct tx_qnx *q)
{
    unsigned i;
    if (!q) return;
    q->live=0;
    tx_usb_close(&q->wifi);
    for (i=1;i<16;i++) {
        if (q->in[i]) usbd_close_pipe(q->in[i]);
        if (q->out[i]) usbd_close_pipe(q->out[i]);
    }
    for (i=0;i<2;i++) {
        if (q->ctl[i]) usbd_close_pipe(q->ctl[i]);
        if (q->dev[i]) usbd_detach(q->dev[i]);
    }
    memset(q,0,sizeof(*q));
}

int tx_qnx_open(struct tx_qnx *q,struct usbd_connection *conn,
                const usbd_device_instance_t *bt,const usbd_device_instance_t *wl)
{
    uint8_t raw[CFG_MAX], device[18], header[9];
    struct tx_usb_setup req={0x80,6,0x0200,0,9};
    struct tx_usb_io io={q,control,bulk_out,bulk_in};
    unsigned i;
    if (!q || q->live || q->dev[0] || q->dev[1] || !conn || !bt || !wl ||
        bt->ident.vendor!=TX_USB_VID || bt->ident.device!=TX_USB_PID ||
        wl->ident.vendor!=TX_USB_VID || wl->ident.device!=TX_USB_PID ||
        bt->path!=wl->path || bt->devno!=wl->devno || bt->generation!=wl->generation ||
        bt->config!=1 || wl->config!=1 || bt->iface!=0 || wl->iface!=2 ||
        bt->alternate || wl->alternate) return -1;
    q->live=1;
    for (i=0;i<2;i++) {
        usbd_device_instance_t inst=i==HCI ? *bt : *wl;
        struct usbd_desc_node *node=NULL;
        const uint8_t *dd;
        if (usbd_attach(conn,&inst,0,&q->dev[i])!=EOK || !q->dev[i]) goto fail;
        dd=(const uint8_t *)usbd_device_descriptor(q->dev[i],&node);
        if (!dd || dd[0]!=18 || dd[1]!=1 || le(dd+8)!=TX_USB_VID || le(dd+10)!=TX_USB_PID ||
            (i && memcmp(dd,device,sizeof(device)))) goto fail;
        memcpy(device,dd,sizeof(device));
        if (usbd_open_pipe(q->dev[i],(usbd_descriptors_t *)(void *)dd,&q->ctl[i])!=EOK ||
            !q->ctl[i]) goto fail;
    }
    /* Read the config in two standard requests, never assume memory after a
     * cached descriptor is contiguous. No set-configuration or alternate. */
    if (transfer(q,q->ctl[WLAN],CTL,1,&req,header,NULL,9,MS)!=9 || header[0]!=9 || header[1]!=2)
        goto fail;
    req.length=le(header+2);
    if (req.length<9 || req.length>CFG_MAX ||
        transfer(q,q->ctl[WLAN],CTL,1,&req,raw,NULL,req.length,MS)!=req.length ||
        memcmp(raw,header,sizeof(header)) ||
        tx_usb_open(&q->wifi,device,sizeof(device),raw,req.length,&io) ||
        open_eps(q,HCI) || open_eps(q,WLAN)) goto fail;
    q->hci.send_cmd=hci_cmd; q->hci.recv_evt=hci_evt;
    q->hci.send_acl=hci_send; q->hci.recv_acl=hci_recv; q->hci.close=hci_close;
    return 0;
fail:
    tx_qnx_close(q);
    return -1;
}
#endif /* CIC_TX10UB_LAB */
