/* Host-only fake for aa_usb_qnx.c. Compile from repository root with
 * cc -std=c99 -pthread -idirafter tools/radio-sh4-abi aa/tests/test_aa_usb_devices.c
 * and repeat with -DCICAA_EXPERIMENTAL_RADIO. No QNX SDK or USB device required. */
#define _POSIX_C_SOURCE 200809L
#define CICAA_SDK_FREE 1
#include <assert.h>
#include <stdlib.h>
#include <unistd.h>
#define sleep(seconds) ((void)(seconds))
#include "../src/libcicaa/aa_usb_qnx.c"
#undef sleep

struct usbd_connection { int unused; };
struct usbd_device { usbd_device_instance_t instance; };
struct usbd_pipe { int unused; };
struct usbd_urb { unsigned req, len; void *buf; };
static struct usbd_connection conn;
static struct usbd_device device;
static struct usbd_pipe pipe0;
static usbd_device_instance_t stick = {1,2,3,{0x2357,0x013c,0xff,0,0},1,0,0};
static usbd_device_instance_t phone = {1,4,9,{0x04e8,0x6860,6,0,0},1,0,0};
static usbd_descriptors_t ep[2] = {
    {.endpoint={7,5,0x81,2,64,0}}, {.endpoint={7,5,0x02,2,64,0}}
};
static unsigned attached, detached, opens, requests;
static int with_phone, replace, malformed;

int usbd_connect(usbd_connect_parm_t *p,struct usbd_connection **out)
{
    *out=&conn;
    p->funcs->insertion(*out,&stick);
    if(with_phone)p->funcs->insertion(*out,&phone);
    return 0;
}
int usbd_disconnect(struct usbd_connection *c){(void)c;return 0;}
int usbd_attach(struct usbd_connection *c,usbd_device_instance_t *i,size_t n,struct usbd_device **d)
{
    (void)c;(void)n;
    assert(i->ident.vendor!=0x2357 && i->ident.vendor!=0x0bda);
    device.instance=replace?stick:*i;
    *d=&device;
    attached++;
    return 0;
}
int usbd_detach(struct usbd_device *d){assert(d==&device);detached++;return 0;}
usbd_device_descriptor_t *usbd_device_descriptor(struct usbd_device *d,struct usbd_desc_node **node)
{
    static unsigned char dd[18];
    unsigned v=d->instance.ident.vendor,p=d->instance.ident.device;
    (void)node;
    dd[0]=malformed?8:18;dd[1]=1;
    dd[8]=v;dd[9]=v>>8;dd[10]=p;dd[11]=p>>8;
    return (usbd_device_descriptor_t *)dd;
}
usbd_interface_descriptor_t *usbd_interface_descriptor(struct usbd_device *d,_uint8 cfg,_uint8 i,_uint8 alt,struct usbd_desc_node **node)
{(void)cfg;(void)i;(void)alt;(void)node;return (usbd_interface_descriptor_t *)d;}
usbd_descriptors_t *usbd_parse_descriptors(struct usbd_device *d,struct usbd_desc_node *n,_uint8 type,int i,struct usbd_desc_node **out)
{(void)d;(void)n;(void)type;(void)out;return i<2?&ep[i]:NULL;}
int usbd_open_pipe(struct usbd_device *d,usbd_descriptors_t *desc,struct usbd_pipe **p)
{(void)d;(void)desc;opens++;*p=&pipe0;return 0;}
int usbd_close_pipe(struct usbd_pipe *p){(void)p;return 0;}
int usbd_abort_pipe(struct usbd_pipe *p){(void)p;return 0;}
void *usbd_alloc(size_t n){return malloc(n);}
void usbd_free(void *p){free(p);}
struct usbd_urb *usbd_alloc_urb(struct usbd_urb *u){(void)u;return calloc(1,sizeof(*u));}
struct usbd_urb *usbd_free_urb(struct usbd_urb *u){free(u);return NULL;}
int usbd_setup_bulk(struct usbd_urb *u,_uint32 flags,void *b,_uint32 n)
{(void)u;(void)flags;(void)b;(void)n;abort();}
int usbd_setup_vendor(struct usbd_urb *u,_uint32 flags,_uint16 req,_uint16 type,_uint16 val,_uint16 idx,void *b,_uint32 n)
{
    (void)flags;(void)type;(void)val;
    assert(device.instance.ident.vendor==phone.ident.vendor);
    assert(req==(requests==0?51:requests<=6?52:53));
    if(req==52)assert(idx==requests-1);
    requests++;
    u->req=req;u->len=n;u->buf=b;
    return 0;
}
int usbd_io(struct usbd_urb *u,struct usbd_pipe *p,void (*cb)(struct usbd_urb *,struct usbd_pipe *,void *),void *arg,_uint32 ms)
{
    (void)p;(void)cb;(void)arg;(void)ms;
    if(u->req==51){assert(u->len==2);memcpy(u->buf,"\x02\x00",2);}
    if(u->req==53){
        usbd_device_instance_t accessory=phone;
        accessory.ident.vendor=GOOGLE_VID;
        accessory.ident.device=AOA_PID_ACC_ADB;
        accessory.generation++;
        rem(&conn,&phone);
        ins(&conn,&accessory);
    }
    return 0;
}
int usbd_urb_status(struct usbd_urb *u,_uint32 *st,_uint32 *n)
{*st=USBD_STATUS_CMP;*n=u->len;return 0;}
static void logger(const char *fmt,...){(void)fmt;}
static void status(const char *s){(void)s;}

static void exercise(unsigned vendor,unsigned product)
{
    aa_transport_t t={0};
    stick.ident.vendor=vendor;stick.ident.device=product;
    with_phone=replace=malformed=0;
    attached=detached=opens=requests=0;
    assert(aa_usb_open(logger,status,2,&t)==-2);
    aa_usb_close();
    assert(!attached && !opens && !requests);
    with_phone=1;
#ifdef CICAA_EXPERIMENTAL_RADIO
    assert(aoa_switch(&stick)==-1 && !attached);
    assert(!aa_usb_inventory_begin(logger));
    assert(aa_usb_inventory_snapshot()==(AA_DEVICE_PHONE|(aa_is_radio(vendor,product)?AA_DEVICE_RADIO:0)));
    aa_usb_close();
    /* An already active accessory also tries its bulk pipes if restart
     * fails. Both attempts must reject a newly attached radio. */
    int restart=phone.ident.vendor==GOOGLE_VID;
    replace=1;
    assert(aa_usb_open(logger,status,1,&t)==(restart?-3:-2));
    aa_usb_close();
    assert(attached==(restart?2u:1u) && detached==attached && !opens && !requests);
    replace=0;malformed=1;
    assert(aa_usb_open(logger,status,1,&t)==(restart?-3:-2));
    aa_usb_close();
    assert(attached==(restart?4u:2u) && detached==attached && !opens && !requests);
    malformed=0;
#endif
    attached=detached=0;
    assert(!aa_usb_open(logger,status,2,&t));
    assert(t.send && t.recv && requests==8 && opens==3 && attached==2);
    aa_usb_close();
    assert(detached==attached);
}

int main(void)
{
    exercise(0x2357,0x013c);
    exercise(0x0bda,0xc820);
#ifdef CICAA_EXPERIMENTAL_RADIO
    assert(!aa_is_radio(0x3625,0x010b));
    exercise(0x3625,0x010b);
#endif
    exercise(0x2357,0xffff);
    exercise(0x0bda,0xffff);
    phone.ident.vendor=GOOGLE_VID;phone.ident.device=AOA_PID_ACC;
    exercise(0x2357,0x013c);
    puts("PASS AA USB radio exclusion, phone negotiation, re-enumeration and AOA restart");
    return 0;
}
