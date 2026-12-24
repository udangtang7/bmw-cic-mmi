/*
 * TX10UB Nano opt-in transport. No USB enumeration or hardware backend.
 *
 * High-speed topology: Linux commit d9da920233ec85af8b9c87154f2721a7dc4623f5.
 * Register format, queue IDs, endpoint order and ZLP policy: rtw89 core.h,
 * usb.c, usb.h and rtw8851bu.c at Linux a79543c10b2022bbe6bc557a4c2f945f3b959e9e.
 * This does not initialize the 8851B MAC or claim the Bluetooth interfaces.
 */
#include "tx_usb.h"
#ifdef CIC_TX10UB_LAB
#include <string.h>

static const struct tx_usb_layout expected = {
    .config = 1, .hci_if = 0, .wlan_if = 2,
    .bt_event_in = 0x81, .bt_acl_in = 0x82, .bt_acl_out = 0x02,
    .wlan_in = 0x84, .wlan_out = {0x05, 0x06, 0x07, 0x09, 0x0a, 0x0b, 0x0c}
};

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

struct descriptor_cursor {
    const uint8_t *p;
    size_t left;
};

/* Only accept the observed topology in descriptor order. No search for an
 * endpoint inside untrusted descriptor bodies or across interface boundaries. */
static const uint8_t *take(struct descriptor_cursor *c, uint8_t type, uint8_t len)
{
    const uint8_t *p = c->p;
    if (c->left < len || p[0] != len || p[1] != type)
        return NULL;
    c->left -= len;
    c->p += len;
    return p;
}

static int interface_matches(struct descriptor_cursor *c, uint8_t num, uint8_t alt,
                             uint8_t endpoints)
{
    const uint8_t *p = take(c, 4, 9);
    if (!p || p[2] != num || p[3] != alt || p[4] != endpoints)
        return 0;
    if (num == expected.wlan_if)
        return p[5] == 0xff && p[6] == 0xff && p[7] == 0xff;
    return p[5] == 0xe0 && p[6] == 1 && p[7] == 1;
}

static int endpoint_matches(struct descriptor_cursor *c, uint8_t addr, uint8_t attr,
                            uint16_t mps, uint8_t interval)
{
    const uint8_t *p = take(c, 5, 7);
    return p && p[2] == addr && p[3] == attr && le16(p + 4) == mps && p[6] == interval;
}

int tx_usb_parse(const uint8_t *device, size_t device_len, const uint8_t *config,
                 size_t config_len, struct tx_usb_layout *out)
{
    static const uint8_t sco_sizes[] = {0, 9, 17, 25, 33, 49, 63};
    struct descriptor_cursor c = {config, config_len};
    const uint8_t *p;
    unsigned i;
    if (!out)
        return -1;
    memset(out, 0, sizeof(*out));
    if (!device || !config || device_len != 18 || device[0] != 18 || device[1] != 1 ||
        le16(device + 2) != 0x0200 || device[4] != 0xef || device[5] != 2 ||
        device[6] != 1 || device[7] != 64 || le16(device + 8) != TX_USB_VID ||
        le16(device + 10) != TX_USB_PID || le16(device + 12) != 0 || device[17] != 1)
        return -1;
    p = take(&c, 2, 9);
    if (!p || le16(p + 2) != config_len || p[4] != 3 || p[5] != expected.config ||
        p[7] != 0xe0 || p[8] != 250)
        return -1;
    p = take(&c, 11, 8);
    if (!p || p[2] != expected.hci_if || p[3] != 2 || p[4] != 0xe0 ||
        p[5] != 1 || p[6] != 1)
        return -1;
    if (!interface_matches(&c, expected.hci_if, 0, 3) ||
        !endpoint_matches(&c, expected.bt_event_in, 3, 16, 4) ||
        !endpoint_matches(&c, expected.bt_acl_out, 2, TX_USB_MPS, 0) ||
        !endpoint_matches(&c, expected.bt_acl_in, 2, TX_USB_MPS, 0))
        return -1;
    /* Validate every alternate setting, but never expose SCO as a pipe. */
    for (i = 0; i < sizeof(sco_sizes); ++i)
        if (!interface_matches(&c, 1, (uint8_t)i, 2) ||
            !endpoint_matches(&c, 0x03, 1, sco_sizes[i], 4) ||
            !endpoint_matches(&c, 0x83, 1, sco_sizes[i], 4))
            return -1;
    if (!interface_matches(&c, expected.wlan_if, 0, 1 + TX_USB_OUT_COUNT) ||
        !endpoint_matches(&c, expected.wlan_in, 2, TX_USB_MPS, 0))
        return -1;
    for (i = 0; i < TX_USB_OUT_COUNT; ++i)
        if (!endpoint_matches(&c, expected.wlan_out[i], 2, TX_USB_MPS, 0))
            return -1;
    if (c.left)
        return -1;
    *out = expected;
    return 0;
}

static int valid_layout(const struct tx_usb_layout *l)
{
    return l && l->config == expected.config && l->hci_if == expected.hci_if &&
           l->wlan_if == expected.wlan_if && l->bt_event_in == expected.bt_event_in &&
           l->bt_acl_in == expected.bt_acl_in && l->bt_acl_out == expected.bt_acl_out &&
           l->wlan_in == expected.wlan_in &&
           !memcmp(l->wlan_out, expected.wlan_out, sizeof(l->wlan_out));
}

static int valid_io(const struct tx_usb_io *io)
{
    return io && io->control && io->bulk_out && io->bulk_in;
}

void tx_usb_close(struct tx_usb *usb)
{
    if (usb)
        *usb = (struct tx_usb){0};
}

int tx_usb_open(struct tx_usb *usb, const uint8_t *device, size_t device_len,
                const uint8_t *config, size_t config_len, const struct tx_usb_io *io)
{
    struct tx_usb fresh = {0};
    if (!usb)
        return -1;
    if (!valid_io(io) ||
        tx_usb_parse(device, device_len, config, config_len, &fresh.layout)) {
        tx_usb_close(usb);
        return -1;
    }
    fresh.io = *io;
    *usb = fresh;
    return 0;
}

int tx_usb_bulk_endpoint(const struct tx_usb_layout *layout, enum tx_usb_queue queue,
                         uint8_t *ep)
{
    unsigned slot;
    if (!ep)
        return -1;
    *ep = 0;
    if (!valid_layout(layout))
        return -1;
    switch (queue) {
    case TX_USB_MGMT: slot = 0; break;
    case TX_USB_HIGH: slot = 1; break;
    case TX_USB_H2C: slot = 2; break;
    case TX_USB_ACH0: case TX_USB_ACH1: case TX_USB_ACH2: case TX_USB_ACH3:
        slot = 3 + (unsigned)queue;
        break;
    default: return -1;
    }
    *ep = layout->wlan_out[slot];
    return 0;
}

int tx_usb_plan(int read, uint32_t addr, size_t width, struct tx_usb_setup *out)
{
    if (!out)
        return -1;
    *out = (struct tx_usb_setup){0};
    if ((read != 0 && read != 1) || (width != 1 && width != 2 && width != 4) ||
        addr > 0x1000000u - width)
        return -1;
    out->request_type = read ? 0xc0 : 0x40;
    out->request = 0x05;
    out->value = (uint16_t)addr;
    out->index = (uint16_t)(addr >> 16);
    out->length = (uint16_t)width;
    return 0;
}

static int ready(const struct tx_usb *usb)
{
    return usb && valid_layout(&usb->layout) && valid_io(&usb->io);
}

static int control(struct tx_usb *usb, const struct tx_usb_setup *setup, uint8_t *bytes)
{
    if (usb->io.control(usb->io.ctx, setup, bytes) != (int)setup->length) {
        tx_usb_close(usb);
        return -1;
    }
    return 0;
}

int tx_usb_read(struct tx_usb *usb, uint32_t addr, size_t width, uint32_t *value)
{
    struct tx_usb_setup setup;
    uint8_t bytes[4] = {0};
    unsigned i;
    if (!value)
        return -1;
    *value = 0;
    if (!ready(usb) || tx_usb_plan(1, addr, width, &setup) || control(usb, &setup, bytes))
        return -1;
    for (i = 0; i < width; ++i)
        *value |= (uint32_t)bytes[i] << (8 * i);
    return 0;
}

int tx_usb_write(struct tx_usb *usb, uint32_t addr, size_t width, uint32_t value)
{
    struct tx_usb_setup setup;
    uint8_t bytes[4] = {0};
    unsigned i;
    if (!ready(usb) || tx_usb_plan(0, addr, width, &setup) ||
        (width < 4 && value >> (8 * width)))
        return -1;
    for (i = 0; i < width; ++i)
        bytes[i] = (uint8_t)(value >> (8 * i));
    return control(usb, &setup, bytes);
}

int tx_usb_send(struct tx_usb *usb, enum tx_usb_queue queue, const uint8_t *buf, size_t len)
{
    uint8_t ep;
    int zlp;
    if (!usb || !valid_io(&usb->io) || !buf || !len || len > TX_USB_MAX_BULK ||
        tx_usb_bulk_endpoint(&usb->layout, queue, &ep))
        return -1;
    zlp = len % TX_USB_MPS == 0;
    /* The H2C builder must pad before encoding the command's TXWD length. */
    if (queue == TX_USB_H2C && (zlp || len <= 24))
        return -1;
    if (usb->io.bulk_out(usb->io.ctx, ep, buf, len, zlp) != (int)len) {
        tx_usb_close(usb);
        return -1;
    }
    return 0;
}

int tx_usb_receive(struct tx_usb *usb, uint8_t *buf, size_t cap, size_t *n)
{
    int got;
    if (!n)
        return -1;
    *n = 0;
    if (!ready(usb) || !buf || !cap || cap > TX_USB_MAX_BULK)
        return -1;
    got = usb->io.bulk_in(usb->io.ctx, usb->layout.wlan_in, buf, cap);
    if (got < 0 || (size_t)got > cap) {
        tx_usb_close(usb);
        return -1;
    }
    *n = (size_t)got;
    return 0;
}
#endif /* CIC_TX10UB_LAB */
