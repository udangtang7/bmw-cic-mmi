/* Synthetic descriptors and transfer fakes only. */
#include "../src/tx10ub/tx_usb.h"
#include "tx_usb_fixture.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEVICE tx_usb_device_fixture, sizeof(tx_usb_device_fixture)
#define CONFIG tx_usb_config_fixture, sizeof(tx_usb_config_fixture)

static int config_string(size_t i)
{
    /* iConfiguration, iFunction, iInterface on HCI, WLAN and each SCO alt. */
    return i == 6 || i == 16 || i == 25 || i == 216 ||
           (i >= 55 && i <= 193 && (i - 55) % 23 == 0);
}

static void descriptors(void)
{
    uint8_t d[sizeof(tx_usb_device_fixture)], c[sizeof(tx_usb_config_fixture) + 2];
    struct tx_usb_layout layout;
    const struct tx_usb_layout empty = {0};
    size_t i;
    unsigned bit;
    assert(sizeof(d) == 18 && sizeof(tx_usb_config_fixture) == 273);
    assert(!tx_usb_parse(DEVICE, CONFIG, &layout));
    assert(layout.config == 1 && layout.wlan_if == 2 && layout.hci_if == 0);
    assert(layout.bt_event_in == 0x81 && layout.bt_acl_in == 0x82 &&
           layout.bt_acl_out == 2 && layout.wlan_in == 0x84);
    assert(tx_usb_parse(NULL, 18, CONFIG, &layout) == -1);
    assert(!memcmp(&layout, &empty, sizeof(empty)));
    assert(tx_usb_parse(DEVICE, NULL, 273, &layout) == -1);
    assert(tx_usb_parse(DEVICE, CONFIG, NULL) == -1);
    assert(tx_usb_parse(DEVICE, tx_usb_config_fixture, SIZE_MAX, &layout) == -1);
    assert(tx_usb_parse(d, SIZE_MAX, CONFIG, &layout) == -1);
    for (i = 0; i < sizeof(d); ++i)
        assert(tx_usb_parse(tx_usb_device_fixture, i, CONFIG, &layout) == -1);

    /* Set wTotalLength to every truncated length as well, so validation
     * reaches each descriptor. Exact-size allocations expose ASan overreads. */
    for (i = 0; i < sizeof(tx_usb_config_fixture); ++i) {
        uint8_t *prefix = malloc(i ? i : 1);
        assert(prefix);
        memcpy(prefix, tx_usb_config_fixture, i);
        if (i >= 4) {
            prefix[2] = (uint8_t)i;
            prefix[3] = (uint8_t)(i >> 8);
        }
        assert(tx_usb_parse(DEVICE, prefix, i, &layout) == -1);
        assert(!memcmp(&layout, &empty, sizeof(empty)));
        free(prefix);
    }

    /* Flip every bit individually, including addresses, endpoint owner,
     * type, length, MPS, alternate numbers, intervals, revision and both IDs.
     * Only string indices may vary in this high-speed profile. */
    memcpy(d, tx_usb_device_fixture, sizeof(d));
    memcpy(c, tx_usb_config_fixture, sizeof(tx_usb_config_fixture));
    for (bit = 1; bit <= 128; bit <<= 1) {
        for (i = 0; i < sizeof(d); ++i) {
            d[i] ^= bit;
            assert(tx_usb_parse(d, sizeof(d), CONFIG, &layout) ==
                   ((i >= 14 && i <= 16) ? 0 : -1));
            d[i] ^= bit;
        }
        for (i = 0; i < sizeof(tx_usb_config_fixture); ++i) {
            c[i] ^= bit;
            assert(tx_usb_parse(DEVICE, c, sizeof(tx_usb_config_fixture), &layout) ==
                   (config_string(i) ? 0 : -1));
            c[i] ^= bit;
        }
    }
    c[2] += 2;
    c[sizeof(c) - 2] = 2;
    c[sizeof(c) - 1] = 0xff;
    assert(tx_usb_parse(DEVICE, c, sizeof(c), &layout) == -1);
    c[2] -= 2;
    c[226] = 0x06; c[233] = 0x05; /* swapped WLAN out slots */
    assert(tx_usb_parse(DEVICE, c, sizeof(tx_usb_config_fixture), &layout) == -1);
    c[226] = 0x03; /* SCO output on WLAN */
    assert(tx_usb_parse(DEVICE, c, sizeof(tx_usb_config_fixture), &layout) == -1);
}

static void setup_plans(void)
{
    struct tx_usb_setup s;
    static const size_t bad_widths[] = {0, 3, 5, 8, 65537u, SIZE_MAX};
    unsigned i;
    assert(!tx_usb_plan(1, 0x123456, 4, &s));
    assert(s.request_type == 0xc0 && s.request == 5 && s.length == 4 &&
           s.value == 0x3456 && s.index == 0x12);
    assert(!tx_usb_plan(0, 0xabcdef, 1, &s));
    assert(s.request_type == 0x40 && s.value == 0xcdef && s.index == 0xab);
    assert(!tx_usb_plan(1, 0, 1, &s));
    assert(!tx_usb_plan(1, 0xffffff, 1, &s));
    assert(!tx_usb_plan(1, 0xfffffe, 2, &s));
    assert(!tx_usb_plan(0, 0xfffffc, 4, &s));
    assert(tx_usb_plan(0, 0xfffffd, 4, &s) == -1);
    assert(!s.request_type && !s.request && !s.value && !s.index && !s.length);
    assert(tx_usb_plan(1, 0xffffff, 2, &s) == -1);
    assert(tx_usb_plan(1, 0x1000000, 1, &s) == -1);
    assert(tx_usb_plan(1, UINT32_MAX, 4, &s) == -1);
    assert(tx_usb_plan(2, 0, 1, &s) == -1 && tx_usb_plan(-1, 0, 1, &s) == -1);
    assert(tx_usb_plan(0, 0, 1, NULL) == -1);
    for (i = 0; i < sizeof(bad_widths) / sizeof(bad_widths[0]); ++i)
        assert(tx_usb_plan(1, 0, bad_widths[i], &s) == -1);
}

struct fake {
    struct tx_usb_setup setup;
    uint8_t bytes[4], endpoint;
    unsigned calls;
    int zlp, result;
};

static int mock_control(void *ctx, const struct tx_usb_setup *s, uint8_t *data)
{
    struct fake *f = ctx;
    assert(s->request == 5 && s->length <= sizeof(f->bytes));
    f->calls++;
    f->setup = *s;
    if (s->request_type == 0xc0)
        memcpy(data, f->bytes, s->length);
    else {
        assert(s->request_type == 0x40);
        memcpy(f->bytes, data, s->length);
    }
    return f->result;
}

static int mock_out(void *ctx, uint8_t ep, const uint8_t *data, size_t len, int zlp)
{
    struct fake *f = ctx;
    assert(data && len && len <= TX_USB_MAX_BULK);
    f->calls++;
    f->endpoint = ep;
    f->zlp = zlp;
    return f->result;
}

static int mock_in(void *ctx, uint8_t ep, uint8_t *data, size_t cap)
{
    struct fake *f = ctx;
    assert(data && cap && cap <= TX_USB_MAX_BULK);
    f->calls++;
    f->endpoint = ep;
    if (f->result > 0 && (size_t)f->result <= cap)
        memset(data, 0xaa, (size_t)f->result);
    return f->result;
}

static void bind_fake(struct tx_usb *usb, struct fake *f)
{
    const struct tx_usb_io io = {f, mock_control, mock_out, mock_in};
    unsigned before = f->calls;
    assert(!tx_usb_open(usb, DEVICE, CONFIG, &io));
    assert(f->calls == before);
}

static void registers(void)
{
    struct fake f = {0};
    struct tx_usb usb;
    unsigned i;
    uint32_t value = 0;
    static const uint32_t values[] = {0x81, 0xa581, 0xfedca581};
    const uint8_t bytes[] = {0x81, 0xa5, 0xdc, 0xfe};
    bind_fake(&usb, &f);
    assert(tx_usb_write(&usb, 4, 1, 256) == -1);
    assert(tx_usb_write(&usb, 4, 2, 65536) == -1);
    assert(tx_usb_write(&usb, 4, SIZE_MAX, 0) == -1);
    assert(tx_usb_read(&usb, 0x1000000, 1, &value) == -1);
    assert(tx_usb_read(&usb, 0x123456, 4, NULL) == -1);
    assert(!f.calls);
    for (i = 0; i < 3; ++i) {
        unsigned width = 1u << i;
        f.result = (int)width;
        assert(!tx_usb_write(&usb, 0x12ffff, width, values[i]));
        assert(f.setup.value == 0xffff && f.setup.index == 0x12 &&
               f.setup.length == width && f.setup.request_type == 0x40);
        assert(!memcmp(f.bytes, bytes, width));
        assert(!tx_usb_read(&usb, 0x12ffff, width, &value));
        assert(value == values[i] && f.setup.request_type == 0xc0);
    }
    assert(f.calls == 6);
    f.result = 2; /* short read */
    assert(tx_usb_read(&usb, 1, 4, &value) == -1 && !value);
    assert(tx_usb_write(&usb, 1, 2, 1) == -1 && f.calls == 7);
    bind_fake(&usb, &f);
    f.result = 5;
    assert(tx_usb_write(&usb, 1, 4, 0) == -1);
    assert(tx_usb_write(&usb, 1, 4, 0) == -1 && f.calls == 8);
    bind_fake(&usb, &f);
    f.result = -1;
    assert(tx_usb_read(&usb, 1, 1, &value) == -1 && !value);
    assert(f.calls == 9);
}

static void queues(void)
{
    struct fake f = {0};
    struct tx_usb usb;
    static const uint8_t by_dma[] = {9,10,11,12,0,0,0,0,5,6,0,0,7};
    uint8_t buf[TX_USB_MAX_BULK] = {0};
    uint8_t ep;
    unsigned i;
    size_t n;
    bind_fake(&usb, &f);
    assert(TX_USB_MGMT == 8 && TX_USB_HIGH == 9 && TX_USB_H2C == 12);
    f.result = 516;
    for (i = 0; i < 256; ++i) {
        enum tx_usb_queue queue = (enum tx_usb_queue)i;
        uint8_t want = i < sizeof(by_dma) ? by_dma[i] : 0;
        int rc = want ? 0 : -1;
        assert(tx_usb_bulk_endpoint(&usb.layout, queue, &ep) == rc && ep == want);
        assert(tx_usb_send(&usb, queue, buf, 516) == rc);
        if (want)
            assert(f.endpoint == want && f.zlp == 0);
    }
    assert(tx_usb_bulk_endpoint(&usb.layout, (enum tx_usb_queue)-1, &ep) == -1);
    assert(tx_usb_bulk_endpoint(&usb.layout, TX_USB_HIGH, NULL) == -1);
    assert(tx_usb_send(&usb, TX_USB_H2C, buf, 512) == -1);
    assert(tx_usb_send(&usb, TX_USB_H2C, buf, 24) == -1);
    assert(tx_usb_send(&usb, TX_USB_MGMT, buf, 0) == -1);
    assert(tx_usb_send(&usb, TX_USB_MGMT, NULL, 1) == -1);
    assert(tx_usb_send(&usb, TX_USB_MGMT, buf, sizeof(buf) + 1) == -1);
    assert(tx_usb_receive(&usb, buf, 0, &n) == -1 && !n);
    assert(tx_usb_receive(&usb, buf, SIZE_MAX, &n) == -1 && !n);
    assert(tx_usb_receive(&usb, buf, 1, NULL) == -1);
    assert(tx_usb_receive(&usb, NULL, 1, &n) == -1);
    assert(f.calls == 7);
    f.result = TX_USB_MAX_BULK;
    assert(!tx_usb_send(&usb, TX_USB_ACH3, buf, sizeof(buf)) && f.zlp && f.endpoint == 12);
    f.result = 0;
    assert(!tx_usb_receive(&usb, buf, sizeof(buf), &n) && !n && f.endpoint == 0x84);
    f.result = 7;
    assert(!tx_usb_receive(&usb, buf, sizeof(buf), &n) && n == 7);
    assert(buf[0] == 0xaa && buf[6] == 0xaa && !buf[7]);
    f.result = TX_USB_MAX_BULK + 1;
    assert(tx_usb_receive(&usb, buf, sizeof(buf), &n) == -1 && !n);
    assert(tx_usb_receive(&usb, buf, sizeof(buf), &n) == -1 && f.calls == 11);
    bind_fake(&usb, &f);
    f.result = -1;
    assert(tx_usb_receive(&usb, buf, sizeof(buf), &n) == -1 && !n);
    assert(tx_usb_send(&usb, TX_USB_ACH0, buf, 512) == -1 && f.calls == 12);
    bind_fake(&usb, &f);
    f.result = 511;
    assert(tx_usb_send(&usb, TX_USB_ACH0, buf, 512) == -1 && f.zlp);
    assert(tx_usb_send(&usb, TX_USB_ACH0, buf, 512) == -1 && f.calls == 13);
}

static void isolation(void)
{
    struct tx_usb usb = {0};
    struct fake f = {0};
    struct tx_usb_io io = {&f, mock_control, mock_out, mock_in};
    uint8_t data[32] = {0};
    uint32_t value;
    size_t n;
    assert(tx_usb_open(NULL, DEVICE, CONFIG, &io) == -1);
    assert(tx_usb_open(&usb, DEVICE, CONFIG, NULL) == -1);
    bind_fake(&usb, &f);
    assert(tx_usb_open(&usb, DEVICE, NULL, 0, &io) == -1);
    assert(tx_usb_write(&usb, 0, 1, 0) == -1);
    io.control = NULL;
    assert(tx_usb_open(&usb, DEVICE, CONFIG, &io) == -1);
    io.control = mock_control;
    io.bulk_in = NULL;
    assert(tx_usb_open(&usb, DEVICE, CONFIG, &io) == -1);
    io.bulk_in = mock_in;
    io.bulk_out = NULL;
    assert(tx_usb_open(&usb, DEVICE, CONFIG, &io) == -1);
    bind_fake(&usb, &f);
    usb.layout.wlan_out[0] = usb.layout.bt_acl_out;
    assert(tx_usb_send(&usb, TX_USB_MGMT, data, sizeof(data)) == -1);
    assert(tx_usb_read(&usb, 0, 1, &value) == -1);
    bind_fake(&usb, &f);
    usb.layout.wlan_in = 0x83;
    assert(tx_usb_receive(&usb, data, sizeof(data), &n) == -1);
    tx_usb_close(&usb);
    tx_usb_close(NULL);
    assert(tx_usb_receive(&usb, data, sizeof(data), &n) == -1);
    assert(tx_usb_read(NULL, 0, 1, &value) == -1);
    assert(!f.calls);
}

int main(void)
{
    descriptors();
    setup_plans();
    registers();
    queues();
    isolation();
    puts("TX10UB USB: HS topology, SCO isolation, DMA, EP0 and fake I/O passed");
    return 0;
}
